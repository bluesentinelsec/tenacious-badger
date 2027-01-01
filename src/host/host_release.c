/* `badger release`: the version of the project in the current directory tagged and pushed,
 * which starts the workflow that builds it; and, in that workflow, its packages published
 * (badger/project_release.h). */
#include "host_commands.h"

#include "badger/build.h"
#include "badger/cli.h"
#include "badger/command.h"
#include "badger/project_release.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for the current directory's path. */
#define TB_RELEASE_PATH_CAPACITY 4096

/* Does what was asked: `check` and `publish` are tags, or NULL. */
static int tb_host_release(const tb_command_call *call, const tb_project_release_options *options,
                           const char *check, const char *publish)
{
    char *said = NULL;
    int code = TB_BUILD_EXIT_SUCCESS;

    if (check != NULL)
    {
        return tb_project_release_check(options, check);
    }
    code = publish != NULL ? tb_project_release_publish(options, publish, &said)
                           : tb_project_release(options, &said);
    if (said != NULL)
    {
        (void)tb_command_print(call, "%s\n", said);
    }
    tb_str_free(NULL, said);
    return code;
}

int tb_host_command_release(const tb_command_call *call)
{
    bool dry_run = false;
    const char *check = NULL;
    const char *publish = NULL;
    const char *notes = NULL;
    const tb_cli_option options[] = {
        {.long_name = "dry-run",
         .help = "Check all that can be, say what would be done, and do none of it.",
         .flag = &dry_run},
        {.long_name = "check",
         .name = "TAG",
         .help = "Only check that this tag is the one of the version in project.json.",
         .text = &check},
        {.long_name = "publish",
         .name = "TAG",
         .help = "Publish the packages in out/dist as GitHub's release of this tag, which it has. "
                 "The workflow does this.",
         .text = &publish},
        {.long_name = "notes",
         .name = "FILE",
         .help = "With --publish: the file that says what is new. Default: GitHub's own list of "
                 "what changed.",
         .text = &notes},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Release the version that project.json says of the project in the current directory: "
            "what is committed is tagged with it, such as v1.2.0, and the tag is pushed. The "
            "workflow that badger new --ci github writes then builds, tests and packages it on "
            "each system, and publishes the packages. To release the next, raise "
            "\"project_version\" and commit it. The tag is written.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger release --dry-run\n"
                  "  badger release\n"
                  "  badger release --publish v1.2.0 --notes notes.md\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_RELEASE_PATH_CAPACITY] = {0};

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (check != NULL && publish != NULL)
    {
        tb_command_error(call, "--check only checks a tag, and --publish checks it too: give one "
                               "of them");
        return TB_CLI_EXIT_USAGE;
    }
    if (notes != NULL && publish == NULL)
    {
        tb_command_error(call, "--notes is what --publish says of the release");
        return TB_CLI_EXIT_USAGE;
    }
    if (!tb_host_project_directory(call, directory, sizeof(directory)))
    {
        return TB_BUILD_EXIT_FAILURE;
    }
    tb_command_flush(call);
    const tb_project_release_options release = {.directory = directory,
                                                .dry_run = dry_run,
                                                .notes_file = notes,
                                                .color = call->style->color};
    return tb_host_release(call, &release, check, publish);
}
