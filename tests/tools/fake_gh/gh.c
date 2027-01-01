/* In place of GitHub's command line, for the tests of `badger new --github` and `badger
 * release`: it adds the
 * arguments it is given to the file FAKE_GH_LOG names, a line for each run, and answers as
 * FAKE_GH says. It reaches no network and makes nothing. */
#include "badger/environment.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/process.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* What gh exits with where nobody is signed in. */
#define SIGNED_OUT 4

#define TEXT_CAPACITY 4096

static int fail(const char *message, int status)
{
    (void)tb_fmt_print_error("%s\n", message);
    return status;
}

static int answer_user(const char *mode)
{
    if (tb_str_equal(mode, "signed-out"))
    {
        return fail("To get started with GitHub CLI, please run:  gh auth login", SIGNED_OUT);
    }
    if (tb_str_equal(mode, "expired"))
    {
        return fail("gh: Bad credentials (HTTP 401)", EXIT_FAILURE);
    }
    if (tb_str_equal(mode, "offline"))
    {
        return fail("error connecting to api.github.com", EXIT_FAILURE);
    }
    (void)tb_fmt_print("HTTP/2.0 200 OK\n");
    if (!tb_str_equal(mode, "no-scopes"))
    {
        (void)tb_fmt_print("X-Oauth-Scopes: gist, repo%s\n",
                           tb_str_equal(mode, "no-workflow") ? "" : ", workflow");
    }
    (void)tb_fmt_print("\nSomeOne\n");
    return EXIT_SUCCESS;
}

static int create(const char *mode)
{
    if (tb_str_equal(mode, "taken"))
    {
        return fail("GraphQL: Name already exists on this account (createRepository)",
                    EXIT_FAILURE);
    }
    (void)tb_fmt_print("https://github.com/someone/star-road\n");
    return tb_str_equal(mode, "no-push") ? fail("error: failed to push some refs", EXIT_FAILURE)
                                         : EXIT_SUCCESS;
}

static int release(const char *mode, const char *tag)
{
    if (tb_str_equal(mode, "taken"))
    {
        return fail("a release with the same tag name already exists: v1.0.0", EXIT_FAILURE);
    }
    (void)tb_fmt_print("https://github.com/someone/star-road/releases/tag/%s\n", tag);
    return EXIT_SUCCESS;
}

/* A variable's value; empty when it is not set. */
static void read_variable(const char *name, char *buffer, size_t capacity)
{
    size_t length = 0;
    if (tb_environment_get(name, buffer, capacity, &length) != TB_ENVIRONMENT_OK)
    {
        buffer[0] = '\0';
    }
}

static bool write_log(const char *path, size_t count, const char *const *arguments)
{
    tb_file file = {0};
    uint64_t end = 0;
    size_t written = 0;
    char line[TEXT_CAPACITY] = {0};
    size_t used = 0;

    for (size_t index = 1; index < count && used < sizeof(line); index++)
    {
        used += tb_fmt_buffer(line + used, sizeof(line) - used, "%s%s", index > 1 ? "|" : "",
                              arguments[index]);
    }
    if (used + 1 >= sizeof(line) ||
        tb_file_open(tb_path_from_string(path), TB_FILE_WRITE | TB_FILE_CREATE, &file) != TB_FS_OK)
    {
        return false;
    }
    line[used] = '\n';
    const bool kept = tb_file_seek(&file, 0, TB_FILE_END, &end) == TB_FS_OK &&
                      tb_file_write(&file, line, used + 1, &written) == TB_FS_OK;
    return tb_file_close(&file) == TB_FS_OK && kept && written == used + 1;
}

static int answer(size_t count, const char *const *arguments)
{
    char mode[TEXT_CAPACITY] = {0};
    char value[TEXT_CAPACITY] = {0};
    int status = EXIT_SUCCESS;

    read_variable("FAKE_GH_LOG", value, sizeof(value));
    if (count < 2 || !write_log(value, count, arguments))
    {
        return fail("FAKE_GH_LOG names no file that can be written", EXIT_FAILURE);
    }
    read_variable("FAKE_GH", mode, sizeof(mode));
    if (tb_str_equal(arguments[1], "api"))
    {
        status = answer_user(mode);
    }
    else if (tb_str_equal(arguments[1], "config"))
    {
        read_variable("FAKE_GH_PROTOCOL", value, sizeof(value));
        (void)tb_fmt_print("%s\n", value);
    }
    else if (tb_str_equal(arguments[1], "release") && count > 3)
    {
        status = release(mode, arguments[3]);
    }
    else
    {
        status = create(mode);
    }
    return tb_fmt_flush() ? status : EXIT_FAILURE;
}

/* The arguments are read as UTF-8, as gh reads them, and not in Windows' code page. */
int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    int status = EXIT_FAILURE;

    if (tb_process_get_arguments(count, values, &arguments))
    {
        status = answer(arguments.count, arguments.values);
        tb_process_release_arguments(&arguments);
    }
    return status;
}
