/* A new project: its defaults and how they follow what is given, the rules
 * and the messages a user meets, where it may be made, and what it writes,
 * read back as a project. Version control is a backend of the test's own,
 * so that no test depends on the machine's git. */
#include "badger/project_new.h"

#include "badger/data.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/project.h"
#include "badger/ruby_format.h"
#include "badger/str.h"
#include "badger/version.h"

#include "badger/test.h"

#define TEST_PATH_CAPACITY 4096

/* -------------------------------------------------------------------------
 * A version-control backend that records what it is asked.
 * ------------------------------------------------------------------------- */

typedef struct fake_vcs
{
    bool available;
    bool inside;
    bool fail_create;
    const char *user_name;
    const char *user_handle;
    size_t creates;
    char created_in[TEST_PATH_CAPACITY];
} fake_vcs;

static bool fake_available(void *context)
{
    const fake_vcs *const fake = (const fake_vcs *)context;
    return fake->available;
}

static bool fake_inside(void *context, const char *path)
{
    const fake_vcs *const fake = (const fake_vcs *)context;
    (void)path;
    return fake->inside;
}

static bool fake_create(void *context, const char *path, char *message, size_t capacity)
{
    fake_vcs *const fake = (fake_vcs *)context;
    fake->creates++;
    (void)tb_fmt_buffer(fake->created_in, sizeof(fake->created_in), "%s", path);
    /* As git does, a directory of its own in the repository's root; a
     * failure may leave it half made. */
    char metadata[TEST_PATH_CAPACITY] = {0};
    (void)tb_fmt_buffer(metadata, sizeof(metadata), "%s/.git", path);
    const bool made = tb_fs_make_directory(
                          TB_LITERAL(tb_path_view){metadata, tb_str_length(metadata)}) == TB_FS_OK;
    if (fake->fail_create)
    {
        (void)tb_fmt_buffer(message, capacity, "git init failed: no");
        return false;
    }
    return made;
}

static bool fake_user_name(void *context, char *buffer, size_t capacity)
{
    const fake_vcs *const fake = (const fake_vcs *)context;
    if (fake->user_name == NULL)
    {
        return false;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%s", fake->user_name);
    return true;
}

static bool fake_user_handle(void *context, char *buffer, size_t capacity)
{
    const fake_vcs *const fake = (const fake_vcs *)context;
    if (fake->user_handle == NULL)
    {
        return false;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%s", fake->user_handle);
    return true;
}

/* A registry whose git is the fake. */
static tb_vcs_registry *fake_registry(fake_vcs *fake)
{
    tb_vcs_registry *const registry = tb_vcs_registry_create();
    const tb_vcs_backend backend = {.name = "git",
                                    .summary = "git",
                                    .metadata_directory = ".git",
                                    .ignore_file = ".gitignore",
                                    .version = 1,
                                    .context = fake,
                                    .available = fake_available,
                                    .install_hint = "Install git.",
                                    .inside_repository = fake_inside,
                                    .create_repository = fake_create,
                                    .user_name = fake_user_name,
                                    .user_handle = fake_user_handle};
    tb_vcs_register(registry, &backend);
    return registry;
}

/* A fresh temporary directory for a test's projects. */
static void make_workspace(char *path, size_t capacity)
{
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, path, capacity),
                         ==, TB_FS_OK);
}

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

static bool exists(const char *directory, const char *name)
{
    char path[TEST_PATH_CAPACITY] = {0};
    tb_fs_info info = TB_ZERO;
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", directory, name);
    return tb_fs_query(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, &info) == TB_FS_OK;
}

static size_t entries(const char *path)
{
    tb_directory directory = {0};
    char name[TEST_PATH_CAPACITY] = {0};
    size_t required = 0;
    size_t count = 0;
    if (tb_directory_open(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, &directory) !=
        TB_FS_OK)
    {
        return 0;
    }
    while (tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
    {
        count++;
    }
    (void)tb_directory_close(&directory);
    return count;
}

static tb_project_plan *make_plan(const char *workspace, const tb_vcs_registry *registry)
{
    const tb_project_plan_options options = {
        .working_directory = workspace, .vcs = registry, .year = 2026};
    return tb_project_plan_create(&options);
}

static void set(tb_project_plan *plan, tb_project_field field, const char *value)
{
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    TB_TEST_CONTEXT("%s %s", tb_project_field_flag(field), value);
    TB_TEST_REQUIRE(tb_project_plan_set(plan, field, value, message, sizeof(message)));
}

static void expect_refused(tb_project_plan *plan, tb_project_field field, const char *value,
                           const char *expected)
{
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    TB_TEST_CONTEXT("%s %s", tb_project_field_flag(field), value);
    TB_TEST_EXPECT(!tb_project_plan_set(plan, field, value, message, sizeof(message)));
    TB_TEST_EXPECT_STRING(message, ==, expected);
}

/* -------------------------------------------------------------------------
 * Defaults.
 * ------------------------------------------------------------------------- */

TB_TEST(project_new, every_field_has_a_default)
{
    fake_vcs fake = {.available = true, .user_name = "Michael Long"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);
    static const char *const expected[TB_PROJECT_FIELD_COUNT] = {
        "My App",
        "app",
        "c",
        "0.1.0",
        "An application made with badger.",
        "Michael Long",
        "MIT",
        "My-App",
        "Copyright 2026 Michael Long",
        "io.github.michaellong.my-app",
        "github.com/michaellong/my-app",
        "./My-App",
        "git",
        "none",
        "none",
        "latest",
    };

    for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
    {
        const tb_project_field field = (tb_project_field)index;
        char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
        TB_TEST_CONTEXT("%s", tb_project_field_flag(field));
        TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, field), ==, expected[index]);
        TB_TEST_EXPECT(!tb_project_plan_given(plan, field));
        TB_TEST_EXPECT(tb_project_plan_check(plan, field, message, sizeof(message)));
    }
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, defaults_follow_what_is_given)
{
    fake_vcs fake = {.available = true, .user_name = "Michael Long", .user_handle = "MLong"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    set(plan, TB_PROJECT_FIELD_NAME, "Weather Report");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY), ==, "Weather-Report");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY), ==,
                          "./Weather-Report");
    /* git's github.user is the handle, made lowercase. */
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_ID), ==,
                          "io.github.mlong.weather-report");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_MODULE), ==,
                          "github.com/mlong/weather-report");
    set(plan, TB_PROJECT_FIELD_PUBLISHER, "bluesentinelsec");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_COPYRIGHT), ==,
                          "Copyright 2026 bluesentinelsec");
    set(plan, TB_PROJECT_FIELD_BINARY, "weather");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY), ==, "./weather");
    TB_TEST_EXPECT(tb_project_plan_given(plan, TB_PROJECT_FIELD_BINARY));
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, without_a_user_the_publisher_is_unknown_and_named_the_handle)
{
    fake_vcs fake = {.available = true};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_PUBLISHER), ==,
                          "Unknown Publisher");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_ID), ==,
                          "io.github.unknownpublisher.my-app");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, a_directory_given_names_the_project)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work/weather", registry);

    set(plan, TB_PROJECT_FIELD_DIRECTORY, ".");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME), ==, "Weather");
    set(plan, TB_PROJECT_FIELD_DIRECTORY, "tools/weather_report");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME), ==, "Weather Report");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, version_control_is_git_only_where_it_can_be)
{
    fake_vcs fake = {.available = false, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};

    /* Without git, none, with a warning that says what to do; and asking for
     * git says how to get it. */
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_VCS), ==, "none");
    TB_TEST_EXPECT_UINT(tb_project_plan_repository(plan, message, sizeof(message)), ==,
                        TB_PROJECT_REPOSITORY_UNAVAILABLE);
    TB_TEST_EXPECT_STRING(message, ==,
                          "git was not found, so the project has no repository. Once git is "
                          "installed, run `git init` in the project. Install git.");
    expect_refused(plan, TB_PROJECT_FIELD_VCS, "git", "git was not found. Install git.");
    expect_refused(plan, TB_PROJECT_FIELD_VCS, "svn",
                   "\"svn\" is not a version-control system badger knows. Use git or none.");
    /* --vcs none says no repository is wanted: nothing to warn of. */
    set(plan, TB_PROJECT_FIELD_VCS, "none");
    TB_TEST_EXPECT(!tb_project_plan_makes_repository(plan));
    TB_TEST_EXPECT_UINT(tb_project_plan_repository(plan, message, sizeof(message)), ==,
                        TB_PROJECT_REPOSITORY_NONE);
    TB_TEST_EXPECT_STRING(message, ==, "");

    /* Inside a repository already, as Cargo does: none, said in one line. */
    tb_project_plan *const inside = make_plan("/work", registry);
    fake.available = true;
    fake.inside = true;
    TB_TEST_EXPECT_STRING(tb_project_plan_get(inside, TB_PROJECT_FIELD_VCS), ==, "none");
    TB_TEST_EXPECT_UINT(tb_project_plan_repository(inside, message, sizeof(message)), ==,
                        TB_PROJECT_REPOSITORY_INSIDE);
    TB_TEST_EXPECT_STRING(message, ==,
                          "No git repository is made: the project is inside one already.");

    /* With git, outside any repository, one is made, given or not. */
    fake.inside = false;
    TB_TEST_EXPECT_UINT(tb_project_plan_repository(inside, message, sizeof(message)), ==,
                        TB_PROJECT_REPOSITORY_MADE);
    TB_TEST_EXPECT_STRING(message, ==, "");
    set(inside, TB_PROJECT_FIELD_VCS, "git");
    TB_TEST_EXPECT_UINT(tb_project_plan_repository(inside, message, sizeof(message)), ==,
                        TB_PROJECT_REPOSITORY_MADE);
    tb_project_plan_destroy(inside);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

/* -------------------------------------------------------------------------
 * Rules.
 * ------------------------------------------------------------------------- */

TB_TEST(project_new, a_refused_value_says_why_as_the_spec_shows)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    expect_refused(plan, TB_PROJECT_FIELD_NAME, "", "A name can't be empty.");
    expect_refused(plan, TB_PROJECT_FIELD_NAME, "two\nlines", "A name must be one line.");
    expect_refused(plan, TB_PROJECT_FIELD_NAME, "\xff", "A name must be UTF-8.");
    expect_refused(plan, TB_PROJECT_FIELD_VERSION, "1.0",
                   "\"1.0\" is not a semantic version. Use MAJOR.MINOR.PATCH, such as 1.0.0.");
    expect_refused(plan, TB_PROJECT_FIELD_VERSION, "v1.2.3",
                   "\"v1.2.3\" is not a semantic version. Use MAJOR.MINOR.PATCH, such as 1.2.3.");
    expect_refused(plan, TB_PROJECT_FIELD_VERSION, "soon",
                   "\"soon\" is not a semantic version. Use MAJOR.MINOR.PATCH, such as 0.1.0.");
    expect_refused(plan, TB_PROJECT_FIELD_LICENSE, "GPL",
                   "\"GPL\" is not an SPDX license identifier. Did you mean GPL-3.0-only or "
                   "GPL-3.0-or-later?\n  Use \"proprietary\" if the code is not open source.");
    expect_refused(plan, TB_PROJECT_FIELD_LICENSE, "mit",
                   "\"mit\" is not an SPDX license identifier. Did you mean MIT?\n  Use "
                   "\"proprietary\" if the code is not open source.");
    expect_refused(plan, TB_PROJECT_FIELD_TYPE, "plugin",
                   "\"plugin\" is not implemented yet. Use app, game, tool or library.");
    expect_refused(plan, TB_PROJECT_FIELD_TYPE, "demo",
                   "\"demo\" is not a type of project. Use app, game, tool or library.");
    expect_refused(plan, TB_PROJECT_FIELD_LANGUAGE, "rust",
                   "\"rust\" is not a language of badger's. Use c or cpp, or ruby for a tool.");
    expect_refused(plan, TB_PROJECT_FIELD_BINARY, "my tool",
                   "\"my tool\" can't be a program's name: it may hold only letters, digits and "
                   "hyphens.");
    expect_refused(plan, TB_PROJECT_FIELD_ID, "io.github.Me.tool",
                   "\"io.github.Me.tool\" can't be an identifier: it must be all lowercase.");
    expect_refused(plan, TB_PROJECT_FIELD_MODULE, "github/me/tool",
                   "\"github/me/tool\" can't be a module path: it must begin with a host, such "
                   "as github.com.");
    expect_refused(plan, TB_PROJECT_FIELD_DESCRIPTION, "two\nlines",
                   "A description must be one line.");
    /* Nothing refused was kept. */
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME), ==, "My App");
    TB_TEST_EXPECT(!tb_project_plan_given(plan, TB_PROJECT_FIELD_VERSION));
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, any_name_makes_a_project)
{
    /* Its files, its repository and its packages are named by the binary, which is made of
     * a name that cannot be one with the project's type before it. */
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    set(plan, TB_PROJECT_FIELD_NAME, "2048");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY), ==, "App-2048");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_MODULE), ==,
                          "github.com/m/app-2048");
    set(plan, TB_PROJECT_FIELD_TYPE, "library");
    set(plan, TB_PROJECT_FIELD_NAME, "con");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY), ==, "Library-con");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME), ==, "con");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, a_binary_given_frees_the_name)
{
    /* The name does not choose the binary once that is given. */
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    set(plan, TB_PROJECT_FIELD_BINARY, "viewer");
    set(plan, TB_PROJECT_FIELD_NAME, "3D Viewer");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_ID), ==, "io.github.m.viewer");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, fields_have_flags_labels_and_questions)
{
    TB_TEST_EXPECT_STRING(tb_project_field_flag(TB_PROJECT_FIELD_NAME), ==, "--name");
    TB_TEST_EXPECT_STRING(tb_project_field_flag(TB_PROJECT_FIELD_VCS), ==, "--vcs");
    TB_TEST_EXPECT_STRING(tb_project_field_label(TB_PROJECT_FIELD_LICENSE), ==, "License");
    TB_TEST_EXPECT(tb_project_field_asked(TB_PROJECT_FIELD_LICENSE));
    TB_TEST_EXPECT(!tb_project_field_asked(TB_PROJECT_FIELD_BINARY));
    TB_TEST_EXPECT_STRING(tb_project_type_summary("tool"), ==, "a command-line program");
}

TB_TEST(project_new, a_type_and_a_language_go_together)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *plan = make_plan("/work", registry);

    /* An app in Ruby is not made yet, whichever of the two is given first; and
     * a language alone is of the first type there is in it. */
    set(plan, TB_PROJECT_FIELD_LANGUAGE, "ruby");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_TYPE), ==, "tool");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME), ==, "My Tool");
    expect_refused(plan, TB_PROJECT_FIELD_TYPE, "app",
                   "An app in Ruby is not implemented yet. Use tool, or --language c or cpp.");
    expect_refused(plan, TB_PROJECT_FIELD_TYPE, "game",
                   "A game in Ruby is not implemented yet. Use tool, or --language c or cpp.");
    tb_project_plan_destroy(plan);

    plan = make_plan("/work", registry);
    set(plan, TB_PROJECT_FIELD_TYPE, "app");
    expect_refused(plan, TB_PROJECT_FIELD_LANGUAGE, "ruby",
                   "An app in Ruby is not implemented yet. Use c or cpp, or --type tool.");
    set(plan, TB_PROJECT_FIELD_TYPE, "tool");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_LANGUAGE), ==, "c");
    set(plan, TB_PROJECT_FIELD_LANGUAGE, "ruby");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

/* -------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

/* Writes a project of a type in a language, with the examples and without, and checks
 * its files, its manifest, and that no word of a template is left in them. */
static void expect_project(const char *type, const char *language, bool examples, size_t file_count,
                           size_t feature_count)
{
    char workspace[TEST_PATH_CAPACITY] = {0};
    char directory[TEST_PATH_CAPACITY] = {0};
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    const char *names[TB_PROJECT_MOST_FILES] = {NULL};
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_data_registry *const data = tb_data_registry_create(NULL);
    tb_project *project = NULL;

    TB_TEST_CONTEXT("%s in %s, %s the examples", type, language, examples ? "with" : "without");
    make_workspace(workspace, sizeof(workspace));
    tb_project_plan *const plan = make_plan(workspace, registry);
    set(plan, TB_PROJECT_FIELD_TYPE, type);
    set(plan, TB_PROJECT_FIELD_LANGUAGE, language);
    set(plan, TB_PROJECT_FIELD_NAME, "Star Road");
    tb_project_plan_set_examples(plan, examples);
    TB_TEST_REQUIRE_UINT(tb_project_plan_files(plan, names, TB_PROJECT_MOST_FILES), ==, file_count);
    TB_TEST_REQUIRE_UINT(tb_project_plan_write(plan, message, sizeof(message)), ==,
                         TB_PROJECT_WRITE_OK);
    (void)tb_fmt_buffer(directory, sizeof(directory), "%s/Star-Road", workspace);
    for (size_t index = 0; index < file_count; index++)
    {
        const char *const text = tb_project_plan_file_text(plan, names[index]);
        TB_TEST_CONTEXT("%s", names[index]);
        TB_TEST_EXPECT(exists(directory, names[index]));
        TB_TEST_EXPECT(text == NULL ||
                       (tb_str_find(text, 0, TB_STR_END, "@") == TB_STR_NOT_FOUND &&
                        tb_str_find(text, 0, TB_STR_END, "\r") == TB_STR_NOT_FOUND));
    }
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(data), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_project_load(data, directory, NULL, &project, NULL), ==, TB_PROJECT_OK);
    /* A game is an app that begins with another program. */
    TB_TEST_EXPECT_STRING(tb_project_type(project), ==, tb_str_equal(type, "game") ? "app" : type);
    TB_TEST_EXPECT_STRING(tb_project_language(project), ==, language);
    TB_TEST_EXPECT_UINT(tb_project_feature_count(project), ==, feature_count);
    tb_project_destroy(project);
    tb_data_registry_destroy(data);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
    remove_tree(workspace);
}

TB_TEST(project_new, projects_in_c_are_written_and_load_as_projects)
{
    expect_project("app", "c", true, 14, 0);
    expect_project("app", "c", false, 11, 0);
    expect_project("game", "c", true, 14, 0);
    expect_project("game", "c", false, 11, 0);
    expect_project("tool", "c", true, 11, 1);
    expect_project("tool", "c", false, 9, 1);
    expect_project("library", "c", true, 14, 0);
    expect_project("library", "c", false, 11, 0);
}

TB_TEST(project_new, projects_in_cpp_are_written_and_load_as_projects)
{
    expect_project("app", "cpp", true, 14, 0);
    expect_project("app", "cpp", false, 11, 0);
    expect_project("game", "cpp", true, 14, 0);
    expect_project("game", "cpp", false, 11, 0);
    expect_project("tool", "cpp", true, 11, 1);
    expect_project("tool", "cpp", false, 9, 1);
    expect_project("library", "cpp", true, 14, 0);
    expect_project("library", "cpp", false, 11, 0);
}

TB_TEST(project_new, names_the_engine_it_is_built_with)
{
    static const char *const refused[] = {"newest", "v0.14.0", "0.14", "../engine", ""};
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_ENGINE), ==, "latest");
    for (size_t index = 0; index < sizeof(refused) / sizeof(refused[0]); index++)
    {
        char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
        TB_TEST_CONTEXT("%s", refused[index]);
        TB_TEST_EXPECT(!tb_project_plan_set(plan, TB_PROJECT_FIELD_ENGINE, refused[index], message,
                                            sizeof(message)));
        TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "is not a version of badger. Use") !=
                       TB_STR_NOT_FOUND);
    }
    set(plan, TB_PROJECT_FIELD_ENGINE, "0.14.0");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_ENGINE), ==, "0.14.0");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, a_project_in_ruby_names_no_engine)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    set(plan, TB_PROJECT_FIELD_LANGUAGE, "ruby");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_ENGINE), ==, "");
    expect_refused(plan, TB_PROJECT_FIELD_ENGINE, "latest",
                   "A project in Ruby is run and shipped by the badger you have, and names no "
                   "engine.");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, a_project_in_cpp_says_so_in_its_files)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    /* It is called c++ too, and a manifest has the one name for it. */
    set(plan, TB_PROJECT_FIELD_LANGUAGE, "c++");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_LANGUAGE), ==, "cpp");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_TYPE), ==, "app");
    const char *text = tb_project_plan_file_text(plan, "CMakeLists.txt");
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, " LANGUAGES C CXX)\n") != TB_STR_NOT_FOUND);
    text = tb_project_plan_file_text(plan, "README.md");
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "a C++ compiler") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "`src/main.cpp`") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_project_plan_file_text(plan, "src/main.c") == NULL);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

/* What begins the LICENSE file of a project under a license; NULL for no file. */
static void expect_license(const char *license, const char *beginning)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    TB_TEST_CONTEXT("%s", license);
    set(plan, TB_PROJECT_FIELD_COPYRIGHT, "Copyright 2026 Star");
    set(plan, TB_PROJECT_FIELD_LICENSE, license);
    const char *const text = tb_project_plan_file_text(plan, "LICENSE");
    TB_TEST_EXPECT((text != NULL) == (beginning != NULL));
    TB_TEST_EXPECT(text == NULL || (tb_str_starts_with(text, beginning) &&
                                    tb_str_find(text, 0, TB_STR_END, "@") == TB_STR_NOT_FOUND));
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, the_license_is_written_where_badger_has_its_text)
{
    expect_license("MIT", "MIT License\n\nCopyright 2026 Star\n");
    expect_license("ISC", "ISC License\n\nCopyright 2026 Star\n");
    expect_license("0BSD", "BSD Zero Clause License\n\nCopyright 2026 Star\n");
    expect_license("BSD-2-Clause", "BSD 2-Clause License\n\nCopyright 2026 Star\n");
    expect_license("BSD-3-Clause", "BSD 3-Clause License\n\nCopyright 2026 Star\n");
    expect_license("Zlib", "zlib License\n\nCopyright 2026 Star\n");
    expect_license("Apache-2.0", "Apache License\n");
    expect_license("proprietary", "Copyright 2026 Star\nAll rights reserved.\n");
    expect_license("GPL-3.0-only", NULL);
    expect_license("MIT OR Apache-2.0", NULL);
}

TB_TEST(project_new, the_files_of_c_hold_the_projects_values)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    set(plan, TB_PROJECT_FIELD_NAME, "Star Road");
    set(plan, TB_PROJECT_FIELD_TYPE, "game");
    const char *text = tb_project_plan_file_text(plan, "CMakeLists.txt");
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "project(Star-Road LANGUAGES C)\n") !=
                   TB_STR_NOT_FOUND);
    text = tb_project_plan_file_text(plan, "README.md");
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_starts_with(text, "# Star Road\n\nA game made with badger.\n"));
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "\n- `src/player/`") != TB_STR_NOT_FOUND);
    text = tb_project_plan_file_text(plan, ".gitattributes");
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "* text=auto eol=lf\n") != TB_STR_NOT_FOUND);
    /* A picture is written, and has no text to give. */
    TB_TEST_EXPECT(tb_project_plan_file_text(plan, "data/player.png") == NULL);

    /* What is said of the examples goes with them. */
    tb_project_plan_set_examples(plan, false);
    text = tb_project_plan_file_text(plan, "README.md");
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "src/player") == TB_STR_NOT_FOUND);
    text = tb_project_plan_file_text(plan, "src/game.c");
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "player") == TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_project_plan_file_text(plan, "src/player/player.c") == NULL);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, a_ruby_tool_is_written_and_loads_as_a_project)
{
    char workspace[TEST_PATH_CAPACITY] = {0};
    char project_directory[TEST_PATH_CAPACITY] = {0};
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    const char *names[TB_PROJECT_MOST_FILES] = {NULL};
    fake_vcs fake = {.available = true, .user_name = "Michael Long"};
    tb_vcs_registry *const registry = fake_registry(&fake);

    make_workspace(workspace, sizeof(workspace));
    tb_project_plan *const plan = make_plan(workspace, registry);
    set(plan, TB_PROJECT_FIELD_LANGUAGE, "ruby");
    set(plan, TB_PROJECT_FIELD_NAME, "Weather Report");
    set(plan, TB_PROJECT_FIELD_DESCRIPTION, "Prints today's forecast for a city");
    TB_TEST_REQUIRE_UINT(tb_project_plan_files(plan, names, TB_PROJECT_MOST_FILES), ==, 10);
    TB_TEST_REQUIRE_UINT(tb_project_plan_write(plan, message, sizeof(message)), ==,
                         TB_PROJECT_WRITE_OK);
    TB_TEST_EXPECT_UINT(fake.creates, ==, 1);
    (void)tb_fmt_buffer(project_directory, sizeof(project_directory), "%s/Weather-Report",
                        workspace);
    for (size_t index = 0; index < 9; index++)
    {
        TB_TEST_CONTEXT("%s", names[index]);
        TB_TEST_EXPECT(exists(project_directory, names[index]));
    }
    TB_TEST_EXPECT(exists(project_directory, ".git"));
    /* Nothing else is left beside it: the temporary directory is gone. */
    TB_TEST_EXPECT_UINT(entries(workspace), ==, 1);

    tb_data_registry *const data = tb_data_registry_create(NULL);
    tb_project *project = NULL;
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(data), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_project_load(data, project_directory, NULL, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_EXPECT_STRING(tb_project_name(project), ==, "Weather Report");
    TB_TEST_EXPECT_STRING(tb_project_id(project), ==, "io.github.michaellong.weather-report");
    TB_TEST_REQUIRE_UINT(tb_project_feature_count(project), ==, 1);
    TB_TEST_EXPECT_STRING(tb_project_feature(project, 0), ==, "console");
    tb_data_node *const root = tb_data_root(tb_project_document(project));
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "type"), NULL), ==, "tool");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "binary"), NULL), ==, "Weather-Report");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "project_version"), NULL), ==, "0.1.0");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "license"), NULL), ==, "MIT");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "module"), NULL), ==,
                          "github.com/michaellong/weather-report");
    TB_TEST_EXPECT_UINT(tb_data_count(tb_data_get(root, "dependencies")), ==, 0);
    tb_project_destroy(project);
    tb_data_registry_destroy(data);

    /* A second project of the same name finds the first. */
    TB_TEST_EXPECT_UINT(tb_project_plan_write(plan, message, sizeof(message)), ==,
                        TB_PROJECT_WRITE_TAKEN);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
    remove_tree(workspace);
}

TB_TEST(project_new, the_ruby_holds_the_description_escaped)
{
    /* A description with quotes and an interpolation is text in the help. */
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    set(plan, TB_PROJECT_FIELD_LANGUAGE, "ruby");
    set(plan, TB_PROJECT_FIELD_NAME, "Weather Report");
    set(plan, TB_PROJECT_FIELD_DESCRIPTION, "Say \"#{hi}\" \\ there");
    const char *const app = tb_project_plan_file_text(plan, "internal/cli/app.rb");
    TB_TEST_REQUIRE(app != NULL);
    TB_TEST_EXPECT(
        tb_str_find(app, 0, TB_STR_END, "description: \"Say \\\"\\#{hi}\\\" \\\\ there\"") !=
        TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(app, 0, TB_STR_END,
                               "module WeatherReport\n  module Internal\n    module Cli\n") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(app, 0, TB_STR_END, "Badger::Cli.program(\"Weather-Report\"") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(app, 0, TB_STR_END, "program.option(:verbose, :flag") !=
                   TB_STR_NOT_FOUND);
    const char *const main_rb = tb_project_plan_file_text(plan, "main.rb");
    TB_TEST_REQUIRE(main_rb != NULL);
    TB_TEST_EXPECT_STRING(main_rb, ==,
                          "# Weather Report: the entry point. It wires the command line, the "
                          "console log and\n"
                          "# the greeter. It holds no rule of its own.\n"
                          "require(\"internal/cli/app\")\n"
                          "require(\"lib/greeting\")\n"
                          "\n"
                          "def main(args)\n"
                          "  app = WeatherReport::Internal::Cli::App.new\n"
                          "  values = app.run(args)\n"
                          "  log = Badger::Log.get(\"Weather-Report\")\n"
                          "  if values[:verbose]\n"
                          "    log.level = :debug\n"
                          "  else\n"
                          "    log.level = :info\n"
                          "  end\n"
                          "  name = values[:name]\n"
                          "  text = WeatherReport::Greeting.greet(name)\n"
                          "  log.debug(\"debug: greeting #{name}\")\n"
                          "  log.info(text)\n"
                          "  log.warning(\"warning: greeting #{name}\")\n"
                          "  log.error(\"error: greeting #{name}\")\n"
                          "end\n");
    TB_TEST_EXPECT(tb_project_plan_file_text(plan, "project.json") == NULL);
    TB_TEST_EXPECT(tb_project_plan_file_text(plan, "nothing.rb") == NULL);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

/* Every file of Ruby the plan writes, with the examples and without, is as
 * the formatter writes it, with nothing for it to say. */
static void expect_formatted(tb_project_plan *plan)
{
    const char *names[TB_PROJECT_MOST_FILES] = {NULL};
    const size_t count = tb_project_plan_files(plan, names, TB_PROJECT_MOST_FILES);

    for (size_t index = 0; index < count; index++)
    {
        if (!tb_str_ends_with(names[index], ".rb"))
        {
            continue;
        }
        tb_ruby_format_output *output = NULL;
        const char *const text = tb_project_plan_file_text(plan, names[index]);
        char file[TEST_PATH_CAPACITY] = {0};
        TB_TEST_CONTEXT("%s", names[index]);
        TB_TEST_REQUIRE(text != NULL);
        /* The formatter names a file by its last part, as a class's file is. */
        const size_t slash = tb_str_rfind_char(names[index], 0, TB_STR_END, '/');
        (void)tb_fmt_buffer(file, sizeof(file), "%s",
                            slash == TB_STR_NOT_FOUND ? names[index] : names[index] + slash + 1);
        TB_TEST_EXPECT_UINT(tb_ruby_format_source(file, text, tb_str_length(text), &output), ==,
                            TB_RUBY_FORMAT_OK);
        TB_TEST_EXPECT(!tb_ruby_format_changed(output));
        for (size_t at = 0; at < tb_ruby_format_diagnostic_count(output); at++)
        {
            const tb_ruby_format_diagnostic *const said = tb_ruby_format_diagnostic_at(output, at);
            TB_TEST_CONTEXT("%s:%u: %s [%s]", said->file, (unsigned)said->line, said->message,
                            said->rule);
            TB_TEST_EXPECT(false);
        }
        tb_ruby_format_destroy(output);
    }
}

TB_TEST(project_new, the_ruby_is_as_the_formatter_writes_it)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);
    const char *names[TB_PROJECT_MOST_FILES] = {NULL};

    set(plan, TB_PROJECT_FIELD_LANGUAGE, "ruby");
    set(plan, TB_PROJECT_FIELD_NAME, "Weather Report");
    TB_TEST_EXPECT(tb_project_plan_examples(plan));
    TB_TEST_EXPECT_UINT(tb_project_plan_files(plan, names, TB_PROJECT_MOST_FILES), ==, 10);
    expect_formatted(plan);
    tb_project_plan_set_examples(plan, false);
    TB_TEST_EXPECT(!tb_project_plan_examples(plan));
    TB_TEST_EXPECT_UINT(tb_project_plan_files(plan, names, TB_PROJECT_MOST_FILES), ==, 8);
    expect_formatted(plan);
    /* Without the greeter, main greets by itself. The command line does not.
     * Each call replaces the text the previous one returned. */
    const char *app = tb_project_plan_file_text(plan, "internal/cli/app.rb");
    TB_TEST_EXPECT(tb_str_find(app, 0, TB_STR_END, "Greeting") == TB_STR_NOT_FOUND);
    app = NULL;
    const char *const bare = tb_project_plan_file_text(plan, "main.rb");
    TB_TEST_EXPECT(tb_str_find(bare, 0, TB_STR_END, "\"Hello, #{name}!\"") != TB_STR_NOT_FOUND);
    /* Room for fewer names than there are gives as many as fit. */
    TB_TEST_EXPECT_UINT(tb_project_plan_files(plan, names, 2), ==, 2);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, a_directory_with_only_a_repository_is_reused)
{
    char workspace[TEST_PATH_CAPACITY] = {0};
    char repository[TEST_PATH_CAPACITY] = {0};
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);

    make_workspace(workspace, sizeof(workspace));
    (void)tb_fmt_buffer(repository, sizeof(repository), "%s/weather/.git", workspace);
    TB_TEST_REQUIRE_UINT(
        tb_fs_make_directories(TB_LITERAL(tb_path_view){repository, tb_str_length(repository)}), ==,
        TB_FS_OK);
    char directory[TEST_PATH_CAPACITY] = {0};
    (void)tb_fmt_buffer(directory, sizeof(directory), "%s/weather", workspace);
    tb_project_plan *const plan = make_plan(directory, registry);
    set(plan, TB_PROJECT_FIELD_DIRECTORY, ".");
    TB_TEST_EXPECT(tb_project_plan_check_destination(plan, message, sizeof(message)));
    TB_TEST_EXPECT(tb_project_plan_reuses_repository(plan));
    TB_TEST_EXPECT(!tb_project_plan_makes_repository(plan));
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_VCS), ==, "git");
    TB_TEST_REQUIRE_UINT(tb_project_plan_write(plan, message, sizeof(message)), ==,
                         TB_PROJECT_WRITE_OK);
    TB_TEST_EXPECT_UINT(fake.creates, ==, 0);
    TB_TEST_EXPECT(exists(directory, "project.json"));
    TB_TEST_EXPECT(exists(directory, ".git"));
    TB_TEST_EXPECT_UINT(entries(workspace), ==, 1);

    /* Once it is a project, it says so. */
    TB_TEST_EXPECT(!tb_project_plan_check_destination(plan, message, sizeof(message)));
    TB_TEST_EXPECT_STRING(message, ==,
                          "this directory is already a badger project (project.json).");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
    remove_tree(workspace);
}

TB_TEST(project_new, a_directory_not_empty_is_refused_and_left_alone)
{
    char workspace[TEST_PATH_CAPACITY] = {0};
    char file[TEST_PATH_CAPACITY] = {0};
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);

    make_workspace(workspace, sizeof(workspace));
    (void)tb_fmt_buffer(file, sizeof(file), "%s/Weather-Report/notes.txt", workspace);
    TB_TEST_REQUIRE_UINT(
        tb_fs_make_directories(TB_LITERAL(tb_path_view){file, tb_str_length(file) - 10}), ==,
        TB_FS_OK);
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(TB_LITERAL(tb_path_view){file, tb_str_length(file)}, "x", 1), ==,
        TB_FS_OK);
    tb_project_plan *const plan = make_plan(workspace, registry);
    set(plan, TB_PROJECT_FIELD_NAME, "Weather Report");
    TB_TEST_EXPECT_UINT(tb_project_plan_write(plan, message, sizeof(message)), ==,
                        TB_PROJECT_WRITE_TAKEN);
    TB_TEST_EXPECT_STRING(message, ==,
                          "./Weather-Report already exists and is not empty.\n  Choose another "
                          "place with --directory, or another name with --name.");
    TB_TEST_EXPECT_UINT(entries(workspace), ==, 1);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
    remove_tree(workspace);
}

TB_TEST(project_new, a_failed_repository_keeps_the_project_without_one)
{
    char workspace[TEST_PATH_CAPACITY] = {0};
    char project_directory[TEST_PATH_CAPACITY] = {0};
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    fake_vcs fake = {.available = true, .fail_create = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);

    /* A repository is a convenience: the project is made without it, with
     * git's reason to warn of, and keeps nothing of the half-made one. */
    make_workspace(workspace, sizeof(workspace));
    tb_project_plan *const plan = make_plan(workspace, registry);
    TB_TEST_EXPECT_UINT(tb_project_plan_write(plan, message, sizeof(message)), ==,
                        TB_PROJECT_WRITE_UNVERSIONED);
    TB_TEST_EXPECT_STRING(message, ==, "git init failed: no");
    TB_TEST_EXPECT_UINT(fake.creates, ==, 1);
    (void)tb_fmt_buffer(project_directory, sizeof(project_directory), "%s/My-App", workspace);
    TB_TEST_EXPECT(exists(project_directory, "project.json"));
    TB_TEST_EXPECT(exists(project_directory, ".gitignore"));
    TB_TEST_EXPECT(!exists(project_directory, ".git"));
    TB_TEST_EXPECT_UINT(entries(workspace), ==, 1);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
    remove_tree(workspace);
}

TB_TEST(project_new, the_ignore_file_is_short_and_says_why)
{
    fake_vcs fake = {.available = false, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    /* Written even without git, so that a later `git init` finds it:
     * badger's own directories at the root, then what systems and editors
     * leave, and nothing a project might mean to keep. */
    const char *const text = tb_project_plan_file_text(plan, ".gitignore");
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT_STRING(text, ==,
                          "# badger's own, at the project's root: its working files, and the\n"
                          "# builds and packages it writes.\n"
                          "/.badger/\n"
                          "/out/\n"
                          "\n"
                          "# What operating systems leave in a folder.\n"
                          ".DS_Store\n"
                          "Thumbs.db\n"
                          "\n"
                          "# Editors' swap and backup files, and what an IDE keeps for one "
                          "machine.\n"
                          "*.swp\n"
                          "*.swo\n"
                          "*~\n"
                          "/.vs/\n"
                          "/.idea/\n"
                          "/cmake-build-*/\n"
                          "/CMakeUserPresets.json\n"
                          "\n"
                          "# Keys that sign programs, which are never shared.\n"
                          "*.pfx\n"
                          "*.p12\n"
                          "*.pvk\n");
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

/* A forge that records what it is asked. */
typedef struct fake_forge
{
    bool ready;
    bool workflows;
    bool is_public;
    size_t creates;
    char path[TEST_PATH_CAPACITY];
} fake_forge;

static bool fake_forge_ready(void *context, bool workflows, char *message, size_t capacity)
{
    fake_forge *const fake = (fake_forge *)context;
    fake->workflows = workflows;
    (void)tb_fmt_buffer(message, capacity, "%s", fake->ready ? "" : "Sign in.");
    return fake->ready;
}

static bool fake_forge_user(void *context, char *buffer, size_t capacity)
{
    (void)context;
    (void)tb_fmt_buffer(buffer, capacity, "roads");
    return true;
}

static bool fake_forge_create(void *context, const tb_forge_repository *repository, char *url,
                              size_t url_capacity, char *message, size_t capacity)
{
    fake_forge *const fake = (fake_forge *)context;
    fake->creates++;
    fake->is_public = repository->is_public;
    (void)tb_fmt_buffer(fake->path, sizeof(fake->path), "%s", repository->path);
    (void)tb_fmt_buffer(url, url_capacity, "https://forge.example/%s", repository->path);
    (void)tb_fmt_buffer(message, capacity, "%s", "");
    return true;
}

static void fake_forge_command(void *context, const tb_forge_repository *repository, char *buffer,
                               size_t capacity)
{
    (void)context;
    (void)tb_fmt_buffer(buffer, capacity, "forge make %s", repository->path);
}

static bool fake_commit(void *context, const char *path, const char *text, char *message,
                        size_t capacity)
{
    (void)context;
    (void)message;
    (void)capacity;
    return exists(path, "project.json") && tb_str_equal(text, "Create My App");
}

/* A program gives a plan a forge of its own, and a version control that can commit. */
TB_TEST(project_new, a_project_is_put_on_the_forge_it_is_given)
{
    fake_vcs vcs = {.available = true, .user_name = "M"};
    fake_forge fake = {0};
    const tb_forge forge = {.name = "example",
                            .label = "Example",
                            .host = "forge.example",
                            .version = 1,
                            .context = &fake,
                            .ready = fake_forge_ready,
                            .user = fake_forge_user,
                            .create = fake_forge_create,
                            .command = fake_forge_command};
    tb_vcs_registry *const registry = fake_registry(&vcs);
    char workspace[TEST_PATH_CAPACITY] = {0};
    char message[TB_PROJECT_PUBLISH_CAPACITY] = {0};
    make_workspace(workspace, sizeof(workspace));
    const tb_project_plan_options options = {
        .working_directory = workspace, .vcs = registry, .year = 2026, .forge = &forge};
    tb_project_plan *const plan = tb_project_plan_create(&options);

    expect_refused(plan, TB_PROJECT_FIELD_GITHUB, "yes",
                   "\"yes\" does not say who may see it. Use private or public.");
    set(plan, TB_PROJECT_FIELD_MODULE, "forge.example/roads/my-app");
    set(plan, TB_PROJECT_FIELD_GITHUB, "public");
    set(plan, TB_PROJECT_FIELD_CI, "github");
    TB_TEST_REQUIRE_UINT(tb_project_plan_write(plan, message, sizeof(message)), ==,
                         TB_PROJECT_WRITE_OK);
    /* This version control cannot commit, so there is nothing to push. */
    TB_TEST_EXPECT_UINT(tb_project_plan_publish(plan, message, sizeof(message)), ==,
                        TB_PROJECT_PUBLISH_FAILED);
    TB_TEST_EXPECT_STRING(message, ==, "Example takes no project of this version control.");

    tb_vcs_backend committing = *tb_vcs_find(registry, "git");
    committing.version = 3;
    committing.commit_all = fake_commit;
    tb_vcs_register(registry, &committing);
    TB_TEST_EXPECT_UINT(tb_project_plan_publish(plan, message, sizeof(message)), ==,
                        TB_PROJECT_PUBLISH_UNREADY);
    TB_TEST_EXPECT_STRING(message, ==,
                          "Sign in.\n  The project is made and committed, and is not on Example. "
                          "Then run in it:\n    forge make roads/my-app");
    TB_TEST_EXPECT(fake.workflows);
    TB_TEST_EXPECT_UINT(fake.creates, ==, 0u);

    fake.ready = true;
    TB_TEST_EXPECT_UINT(tb_project_plan_publish(plan, message, sizeof(message)), ==,
                        TB_PROJECT_PUBLISH_OK);
    TB_TEST_EXPECT_STRING(message, ==, "https://forge.example/roads/my-app");
    TB_TEST_EXPECT_UINT(fake.creates, ==, 1u);
    TB_TEST_EXPECT_STRING(fake.path, ==, "roads/my-app");
    TB_TEST_EXPECT(fake.is_public);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
    remove_tree(workspace);
}

/* Files and functions of a library are named after it, as C has names. */
TB_TEST(project_new, a_librarys_name_is_made_one_that_c_has)
{
    static const struct
    {
        const char *binary;
        const char *header;
        const char *function;
    } names[] = {
        {"Star-Kit", "include/star_kit/star_kit.h", "STAR_KIT_API const char *star_kit_version("},
        {"a-B-c9", "include/a_b_c9/a_b_c9.h", "A_B_C9_API const char *a_b_c9_version("},
    };
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);

    set(plan, TB_PROJECT_FIELD_TYPE, "library");
    TB_TEST_EXPECT_STRING(tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME), ==, "My Library");
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); index++)
    {
        TB_TEST_CONTEXT("%s", names[index].binary);
        set(plan, TB_PROJECT_FIELD_BINARY, names[index].binary);
        const char *const text = tb_project_plan_file_text(plan, names[index].header);
        TB_TEST_REQUIRE(text != NULL);
        TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, names[index].function) != TB_STR_NOT_FOUND);
    }
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

/* The workflows are written only when asked, and name the badger that wrote them. */
TB_TEST(project_new, a_workflow_is_of_this_badger)
{
    fake_vcs fake = {.available = true, .user_name = "M"};
    tb_vcs_registry *const registry = fake_registry(&fake);
    tb_project_plan *const plan = make_plan("/work", registry);
    static const char *const names[] = {".github/actions/badger/action.yml",
                                        ".github/workflows/release.yml",
                                        ".github/workflows/ci.yml"};
    const char *text = tb_project_plan_file_text(plan, "README.md");

    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "badger release") == TB_STR_NOT_FOUND);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        TB_TEST_EXPECT(tb_project_plan_file_text(plan, names[index]) == NULL);
    }
    set(plan, TB_PROJECT_FIELD_CI, "github");
    text = tb_project_plan_file_text(plan, "README.md");
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "\n## Release it\n") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "@CI@") == TB_STR_NOT_FOUND);
    TB_TEST_REQUIRE(tb_project_plan_file_text(plan, names[1]) != NULL);
    text = tb_project_plan_file_text(plan, names[0]);
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "BADGER_VERSION: \"" TB_VERSION_RELEASE "\"") !=
                   TB_STR_NOT_FOUND);
    text = tb_project_plan_file_text(plan, names[2]);
    TB_TEST_REQUIRE(text != NULL);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "name: My-App-${{ matrix.system }}") !=
                   TB_STR_NOT_FOUND);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
}

TB_TEST(project_new, a_value_that_breaks_its_rule_is_not_written)
{
    char workspace[TEST_PATH_CAPACITY] = {0};
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    /* A default is not a value that a user was told of, and is checked as one. */
    fake_vcs fake = {.available = true, .user_name = "M\tM"};
    tb_vcs_registry *const registry = fake_registry(&fake);

    make_workspace(workspace, sizeof(workspace));
    tb_project_plan *const plan = make_plan(workspace, registry);
    TB_TEST_EXPECT_UINT(tb_project_plan_write(plan, message, sizeof(message)), ==,
                        TB_PROJECT_WRITE_INVALID);
    TB_TEST_EXPECT(tb_str_starts_with(message, "--publisher "));
    TB_TEST_EXPECT_UINT(entries(workspace), ==, 0);
    tb_project_plan_destroy(plan);
    tb_vcs_registry_destroy(registry);
    remove_tree(workspace);
}
