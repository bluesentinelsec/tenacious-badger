/* Dependencies through the developer's own git, against local bare
 * repositories this test makes in a temporary directory and reaches through
 * git's url.<base>.insteadOf, so that nothing touches the network: one
 * repository of two packages, the root's tagged with the repository (an
 * annotated tag) and audio's alone (`audio/v1.2.0`), with an executable
 * file. The checksums are fixed values, the same on every platform. */
#include "badger/dependencies.h"

#include "badger/environment.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

#define TEST_PATH_CAPACITY 4096

/* The checksums of the two packages, computed apart from the engine from
 * their files' bytes. */
#define TEST_KIT_CHECKSUM "sha256:d79d439c8363a181a8d4aafdf6947689c3733b95f5cc4141d2c3788f5e6fc800"
#define TEST_AUDIO_CHECKSUM                                                                        \
    "sha256:1ebc804ab1aad1bc7c06dc3adc7bb9974b529a155b627394e0425889e3d1339c"

static const char test_kit_manifest[] =
    "{\"format\": \"badger-project\", \"version\": 3, \"type\": \"library\", \"name\": \"Kit\", "
    "\"id\": \"io.github.someone.kit\", \"module\": \"github.com/someone/kit\", \"packages\": "
    "[{\"directory\": \"audio\", \"release\": \"alone\"}]}\n";
static const char test_audio_manifest[] =
    "{\"format\": \"badger-project\", \"version\": 3, \"type\": \"library\", \"name\": \"Audio\", "
    "\"id\": \"io.github.someone.audio\", \"module\": \"github.com/someone/kit/audio\"}\n";

static void remove_tree(const char *path)
{
    tb_directory directory = {0};
    char name[TEST_PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_info info = {0};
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

static void write_file(const char *directory, const char *name, const char *text)
{
    char path[TEST_PATH_CAPACITY] = {0};
    char parent[TEST_PATH_CAPACITY] = {0};
    const size_t slash = tb_str_rfind_char(name, 0, TB_STR_END, '/');

    if (slash != TB_STR_NOT_FOUND)
    {
        (void)tb_fmt_buffer(parent, sizeof(parent), "%s/%.*s", directory, (int)slash, name);
        TB_TEST_REQUIRE_UINT(tb_fs_make_directories(tb_path_from_string(parent)), ==, TB_FS_OK);
    }
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", directory, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(tb_path_from_string(path), text, tb_str_length(text)), ==,
                         TB_FS_OK);
}

/* Runs git in `directory` with settings that keep the developer's own
 * configuration out: no signing, no hooks, no line endings converted. */
static void run_git(const char *directory, const char *const *arguments, size_t count)
{
    const char *all[24] = {"-c", "user.name=Badger Test", "-c", "user.email=test@example.com",
                           "-c", "commit.gpgsign=false",  "-c", "tag.gpgsign=false",
                           "-c", "core.autocrlf=false",   "-c", "core.hooksPath=no-hooks"};
    const size_t settings = 12;
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    TB_TEST_REQUIRE_UINT(settings + count, <=, TB_TEST_COUNT_OF(all));
    for (size_t index = 0; index < count; index++)
    {
        all[settings + index] = arguments[index];
    }
    command.program = "git";
    command.arguments = all;
    command.argument_count = settings + count;
    command.directory = directory;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.error = TB_PROCESS_PIPE_CAPTURE;
    command.timeout_milliseconds = 60000;
    const tb_process_status status = tb_process_run(&command, &outcome);
    if (status != TB_PROCESS_EXITED || outcome.exit_code != 0)
    {
        TB_TEST_FAIL("git %s failed: %s", arguments[0],
                     outcome.error != NULL ? outcome.error : tb_process_status_name(status));
    }
    tb_process_outcome_release(&outcome);
}

#define RUN_GIT(directory, ...)                                                                    \
    do                                                                                             \
    {                                                                                              \
        const char *const git_arguments[] = {__VA_ARGS__};                                         \
        run_git((directory), git_arguments, TB_TEST_COUNT_OF(git_arguments));                      \
    } while (false)

/* A file URL of a directory, with `/` between names, ending in `/`. */
static void file_url(const char *path, char *url, size_t capacity)
{
    size_t length = 0;

    if (path[0] == '/')
    {
        length = tb_fmt_buffer(url, capacity, "file://%s/", path);
    }
    else
    {
        length = tb_fmt_buffer(url, capacity, "file:///%s/", path);
    }
    for (size_t index = 0; index < length && index < capacity; index++)
    {
        if (url[index] == '\\')
        {
            url[index] = '/';
        }
    }
}

/* Makes `remote/someone/kit.git` with its two packages tagged. */
static void make_repository(const char *root)
{
    char work[TEST_PATH_CAPACITY] = {0};
    char bare[TEST_PATH_CAPACITY] = {0};

    (void)tb_fmt_buffer(work, sizeof(work), "%s/work", root);
    (void)tb_fmt_buffer(bare, sizeof(bare), "%s/remote/someone/kit.git", root);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directories(tb_path_from_string(work)), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directories(tb_path_from_string(bare)), ==, TB_FS_OK);
    RUN_GIT(bare, "init", "--quiet", "--bare");
    RUN_GIT(work, "init", "--quiet");
    write_file(work, "project.json", test_kit_manifest);
    write_file(work, "lib/kit.rb", "class Kit\nend\n");
    write_file(work, "bin/kit", "#!/bin/sh\necho kit\n");
    write_file(work, "audio/project.json", test_audio_manifest);
    write_file(work, "audio/lib/audio.rb", "class Audio\nend\n");
    RUN_GIT(work, "add", "--all");
    RUN_GIT(work, "update-index", "--chmod=+x", "bin/kit");
    RUN_GIT(work, "commit", "--quiet", "--no-verify", "-m", "The kit");
    RUN_GIT(work, "tag", "-a", "v1.0.0", "-m", "Kit 1.0.0");
    RUN_GIT(work, "tag", "audio/v1.2.0");
    RUN_GIT(work, "push", "--quiet", "--no-verify", bare, "HEAD:refs/heads/main", "--tags");
}

TB_TEST(project_dependencies_git, packages_are_fetched_from_local_repositories_through_git)
{
    const tb_vcs_backend *const git = tb_vcs_git();
    char root[TEST_PATH_CAPACITY] = {0};
    char project[TEST_PATH_CAPACITY] = {0};
    char cache[TEST_PATH_CAPACITY] = {0};
    char remote[TEST_PATH_CAPACITY] = {0};
    char url[TEST_PATH_CAPACITY] = {0};
    char key[TEST_PATH_CAPACITY] = {0};
    char path[TEST_PATH_CAPACITY] = {0};
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    tb_dependencies_options options = TB_DEPENDENCIES_OPTIONS_INIT;
    tb_dependencies_resolution *resolution = NULL;
    tb_fs_info info = {0};
    tb_fs_buffer listing = {0};

    if (!git->available(git->context))
    {
        TB_TEST_SKIP("git is not installed, and fetching needs it");
    }
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){NULL, 0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    make_repository(root);

    /* https://github.com/ is the local directory, for every git this
     * process runs, and for nothing else. */
    (void)tb_fmt_buffer(remote, sizeof(remote), "%s/remote", root);
    file_url(remote, url, sizeof(url));
    (void)tb_fmt_buffer(key, sizeof(key), "url.%s.insteadOf", url);
    TB_TEST_REQUIRE_UINT(tb_environment_set("GIT_CONFIG_COUNT", "1"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_REQUIRE_UINT(tb_environment_set("GIT_CONFIG_KEY_0", key), ==, TB_ENVIRONMENT_OK);
    TB_TEST_REQUIRE_UINT(tb_environment_set("GIT_CONFIG_VALUE_0", "https://github.com/"), ==,
                         TB_ENVIRONMENT_OK);

    (void)tb_fmt_buffer(project, sizeof(project), "%s/game", root);
    (void)tb_fmt_buffer(cache, sizeof(cache), "%s/cache", root);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directories(tb_path_from_string(project)), ==, TB_FS_OK);
    write_file(project, "project.json",
               "{\"format\": \"badger-project\", \"version\": 3, \"type\": \"tool\", \"name\": "
               "\"Game\", \"id\": \"io.github.someone.game\", \"dependencies\": [{\"module\": "
               "\"github.com/someone/kit\", \"version\": \"1.0.0\"}, {\"module\": "
               "\"github.com/someone/kit/audio\", \"version\": \"1.2.0\"}]}");
    options.cache = cache;

    const tb_dependencies_result result =
        tb_dependencies_resolve(project, &options, &resolution, message, sizeof(message));
    if (result != TB_DEPENDENCIES_OK)
    {
        TB_TEST_FAIL("%s: %s", tb_dependencies_result_name(result), message);
    }
    TB_TEST_REQUIRE_UINT(tb_dependencies_resolution_count(resolution), ==, 2);
    const tb_dependency_resolved *const kit = tb_dependencies_resolution_at(resolution, 0);
    const tb_dependency_resolved *const audio = tb_dependencies_resolution_at(resolution, 1);
    TB_TEST_EXPECT_STRING(kit->module, ==, "github.com/someone/kit");
    TB_TEST_EXPECT_STRING(audio->module, ==, "github.com/someone/kit/audio");
    /* One commit, one tree in the cache, shared by both packages. */
    TB_TEST_EXPECT_STRING(kit->commit, ==, audio->commit);
    TB_TEST_EXPECT_UINT(tb_str_length(kit->commit), ==, 40);
    TB_TEST_EXPECT_STRING(kit->checksum, ==, TEST_KIT_CHECKSUM);
    TB_TEST_EXPECT_STRING(audio->checksum, ==, TEST_AUDIO_CHECKSUM);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/lib/audio.rb", audio->directory);
    TB_TEST_EXPECT_UINT(tb_fs_query(tb_path_from_string(path), &info), ==, TB_FS_OK);
    /* Nothing of git is in the tree: it was exported, not cloned. */
    (void)tb_fmt_buffer(path, sizeof(path), "%s/.git", kit->directory);
    TB_TEST_EXPECT_UINT(tb_fs_query(tb_path_from_string(path), &info), ==, TB_FS_NOT_FOUND);
    /* The executable file is known as one, wherever the platform keeps no mode. */
    (void)tb_fmt_buffer(path, sizeof(path), "%s.executables", kit->directory);
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(tb_path_from_string(path), NULL, 4096, &listing), ==,
                         TB_FS_OK);
    TB_TEST_EXPECT_STRING((const char *)listing.data, ==, "bin/kit\n");
    tb_fs_buffer_free(&listing);
    tb_dependencies_resolution_destroy(resolution);

    /* With the cache filled, the same resolution needs no network. */
    options.offline = true;
    TB_TEST_REQUIRE_UINT(
        tb_dependencies_resolve(project, &options, &resolution, message, sizeof(message)), ==,
        TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_resolution_at(resolution, 0)->change, ==,
                        TB_DEPENDENCY_UNCHANGED);
    tb_dependencies_resolution_destroy(resolution);

    (void)tb_environment_unset("GIT_CONFIG_COUNT");
    (void)tb_environment_unset("GIT_CONFIG_KEY_0");
    (void)tb_environment_unset("GIT_CONFIG_VALUE_0");
    remove_tree(root);
}

TB_TEST(project_dependencies_git, a_repository_that_is_not_there_is_said_so)
{
    const tb_vcs_backend *const git = tb_vcs_git();
    char root[TEST_PATH_CAPACITY] = {0};
    char store[TEST_PATH_CAPACITY] = {0};
    char url[TEST_PATH_CAPACITY] = {0};
    char key[TEST_PATH_CAPACITY] = {0};
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

    if (!git->available(git->context))
    {
        TB_TEST_SKIP("git is not installed, and fetching needs it");
    }
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){NULL, 0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    file_url(root, url, sizeof(url));
    (void)tb_fmt_buffer(key, sizeof(key), "url.%s.insteadOf", url);
    TB_TEST_REQUIRE_UINT(tb_environment_set("GIT_CONFIG_COUNT", "1"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_REQUIRE_UINT(tb_environment_set("GIT_CONFIG_KEY_0", key), ==, TB_ENVIRONMENT_OK);
    TB_TEST_REQUIRE_UINT(tb_environment_set("GIT_CONFIG_VALUE_0", "https://github.com/"), ==,
                         TB_ENVIRONMENT_OK);
    (void)tb_fmt_buffer(store, sizeof(store), "%s/store", root);
    tb_dependency_git *const source = tb_dependencies_git_create(git, store);
    const tb_dependency_source *const table = tb_dependencies_git_source(source);
    char *text = NULL;
    size_t length = 0;

    TB_TEST_EXPECT_UINT(table->read_file(table->context, "github.com/nobody/nothing",
                                         "0123456789012345678901234567890123456789", "project.json",
                                         &text, &length, message, sizeof(message)),
                        ==, TB_DEPENDENCIES_SOURCE_FAILED);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "github.com/nobody/nothing") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(text == NULL);
    tb_dependencies_git_destroy(source);
    (void)tb_environment_unset("GIT_CONFIG_COUNT");
    (void)tb_environment_unset("GIT_CONFIG_KEY_0");
    (void)tb_environment_unset("GIT_CONFIG_VALUE_0");
    remove_tree(root);
}
