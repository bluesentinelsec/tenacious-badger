/* badger-data: checks project and scene files, writes them in their full,
 * deterministic form, and writes the schemas an editor reads. It knows the
 * engine's types; a game's own come from the game, with --export-schema.
 * See docs/data-model.md. */
#include "badger/cli.h"
#include "badger/crash.h"
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/project.h"
#include "badger/str.h"
#include "badger/version.h"
#include "badger/vfs.h"

#include <stdlib.h>
#include <string.h>

#define DATA_TOOL_MOST_FILES ((size_t)4096)
#define DATA_TOOL_MOST_MOUNTS ((size_t)16)
/* Bytes of a file read at most. */
#define DATA_TOOL_MOST_BYTES ((size_t)64 << 20)

static const char *const data_tool_stages[] = {"edit", "run", "export"};
/* The stage of each of the names above. */
static const tb_data_stage data_tool_stage_of[] = {TB_DATA_STAGE_EDIT, TB_DATA_STAGE_RUN,
                                                   TB_DATA_STAGE_EXPORT};

static const char *data_tool_files[DATA_TOOL_MOST_FILES] = {0};
static size_t data_tool_file_count = 0;
static const char *data_tool_mounts[DATA_TOOL_MOST_MOUNTS] = {0};
static size_t data_tool_mount_count = 0;
static size_t data_tool_stage = 1;
static bool data_tool_check_only = false;
static const char *data_tool_output = ".";
static const char *data_tool_project = NULL;
static bool data_tool_release = false;

/* The VFS that references are checked in: each --mount POINT=DIRECTORY. */
static bool data_tool_mount(tb_vfs *vfs)
{
    for (size_t index = 0; index < data_tool_mount_count; index++)
    {
        const char *const mount = data_tool_mounts[index];
        const size_t length = tb_str_length(mount);
        const size_t equals = tb_str_find_char(mount, 0, length, '=');
        if (equals == TB_STR_NOT_FOUND)
        {
            (void)tb_fmt_print_error("badger-data: a mount is POINT=DIRECTORY, not %s\n", mount);
            return false;
        }
        if (tb_vfs_mount_directory(vfs, mount, equals, mount + equals + 1, 0) != TB_VFS_OK)
        {
            (void)tb_fmt_print_error("badger-data: cannot mount %s\n", mount);
            return false;
        }
    }
    return true;
}

static void data_tool_print(const tb_data_diagnostics *diagnostics)
{
    tb_data_diagnostic diagnostic = TB_ZERO;

    for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
    {
        tb_data_diagnostics_at(diagnostics, index, &diagnostic);
        (void)tb_fmt_print_error("%s\n", diagnostic.message);
    }
}

/* A file loaded from disk, its diagnostics printed. */
static tb_data_result data_tool_load(const tb_data_registry *registry, tb_vfs *vfs,
                                     const char *path, tb_data_stage stage, tb_fs_buffer *text,
                                     tb_data_document **document)
{
    const tb_path_view view = {path, tb_str_length(path)};
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    const tb_data_load_options options = {
        .file_name = path, .stage = stage, .vfs = data_tool_mount_count > 0 ? vfs : NULL};
    tb_fs_result read = tb_fs_read_file(view, NULL, DATA_TOOL_MOST_BYTES, text);
    tb_data_result result = TB_DATA_OK;

    if (read != TB_FS_OK)
    {
        (void)tb_fmt_print_error("%s: error: %s\n", path, tb_fs_result_name(read));
        tb_data_diagnostics_destroy(diagnostics);
        return TB_DATA_INPUT_FAILED;
    }
    result = tb_data_load(registry, (const char *)text->data, text->length, &options, document,
                          diagnostics);
    data_tool_print(diagnostics);
    tb_data_diagnostics_destroy(diagnostics);
    return result;
}

static int data_tool_check(const tb_cli_outcome *outcome, void *context)
{
    tb_data_registry *const registry = (tb_data_registry *)context;
    tb_vfs *const vfs = tb_vfs_create(NULL);
    int status = EXIT_SUCCESS;

    (void)outcome;
    if (!data_tool_mount(vfs))
    {
        tb_vfs_destroy(vfs);
        return EXIT_FAILURE;
    }
    for (size_t index = 0; index < data_tool_file_count; index++)
    {
        tb_fs_buffer text = {0};
        tb_data_document *document = NULL;
        if (data_tool_load(registry, vfs, data_tool_files[index],
                           data_tool_stage_of[data_tool_stage], &text, &document) != TB_DATA_OK)
        {
            status = EXIT_FAILURE;
        }
        tb_data_document_destroy(document);
        tb_fs_buffer_free(&text);
    }
    tb_vfs_destroy(vfs);
    return status;
}

/* Write a document in full; with --check, only say whether it would change. */
static bool data_tool_format_one(const tb_data_registry *registry, tb_vfs *vfs, const char *path)
{
    tb_fs_buffer text = {0};
    tb_data_document *document = NULL;
    tb_stream sink = {0};
    const unsigned char *bytes = NULL;
    size_t length = 0;
    bool ok = false;

    if (data_tool_load(registry, vfs, path, TB_DATA_STAGE_EDIT, &text, &document) != TB_DATA_OK)
    {
        goto cleanup;
    }
    tb_stream_open_buffer(NULL, &sink);
    if (tb_data_save(document, &sink) != TB_DATA_OK)
    {
        (void)tb_fmt_print_error("%s: error: cannot be written\n", path);
        goto cleanup;
    }
    bytes = tb_stream_buffer_bytes(&sink, &length);
    if (length == text.length && memcmp(bytes, text.data, length) == 0)
    {
        ok = true;
        goto cleanup;
    }
    if (data_tool_check_only)
    {
        (void)tb_fmt_print_error("%s: error: not in its full, deterministic form; run "
                                 "badger-data format\n",
                                 path);
        goto cleanup;
    }
    {
        const tb_path_view view = {path, tb_str_length(path)};
        const tb_fs_result written = tb_fs_replace_file(view, bytes, length);
        if (written != TB_FS_OK)
        {
            (void)tb_fmt_print_error("%s: error: %s\n", path, tb_fs_result_name(written));
            goto cleanup;
        }
    }
    (void)tb_fmt_print("badger-data: wrote %s\n", path);
    ok = true;
cleanup:
    (void)tb_stream_close(&sink);
    tb_data_document_destroy(document);
    tb_fs_buffer_free(&text);
    return ok;
}

static int data_tool_format(const tb_cli_outcome *outcome, void *context)
{
    tb_data_registry *const registry = (tb_data_registry *)context;
    tb_vfs *const vfs = tb_vfs_create(NULL);
    int status = EXIT_SUCCESS;

    (void)outcome;
    for (size_t index = 0; index < data_tool_file_count; index++)
    {
        if (!data_tool_format_one(registry, vfs, data_tool_files[index]))
        {
            status = EXIT_FAILURE;
        }
    }
    tb_vfs_destroy(vfs);
    return status;
}

static int data_tool_schema(const tb_cli_outcome *outcome, void *context)
{
    static const char *const formats[] = {"badger-project", "badger-scene"};
    const tb_data_registry *const registry = (const tb_data_registry *)context;
    const tb_path_view output = {data_tool_output, tb_str_length(data_tool_output)};

    (void)outcome;
    if (tb_fs_make_directories(output) != TB_FS_OK)
    {
        (void)tb_fmt_print_error("badger-data: cannot make %s\n", data_tool_output);
        return EXIT_FAILURE;
    }
    for (size_t index = 0; index < TB_CLI_COUNT_OF(formats); index++)
    {
        char *const name = tb_fmt_string(NULL, "%s.schema.json", formats[index]);
        const tb_path_view leaf = {name, tb_str_length(name)};
        tb_path_result joined = TB_PATH_OK;
        char *const path = tb_path_join_new(NULL, tb_fs_native_style(), output, leaf, &joined);
        tb_stream sink = {0};
        const unsigned char *bytes = NULL;
        size_t length = 0;
        bool written = false;

        tb_stream_open_buffer(NULL, &sink);
        if (path != NULL && tb_data_write_schema(registry, formats[index], &sink) == TB_DATA_OK)
        {
            const tb_path_view target = {path, tb_str_length(path)};
            bytes = tb_stream_buffer_bytes(&sink, &length);
            written = tb_fs_replace_file(target, bytes, length) == TB_FS_OK;
        }
        (void)tb_stream_close(&sink);
        if (written)
        {
            (void)tb_fmt_print("badger-data: wrote %s\n", path);
        }
        else
        {
            (void)tb_fmt_print_error("badger-data: cannot write %s\n", name);
        }
        tb_str_free(NULL, path);
        tb_str_free(NULL, name);
        if (!written)
        {
            return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}

/* A project and every scene it reaches, checked with its content mounted. */
static int data_tool_check_project(const tb_cli_outcome *outcome, void *context)
{
    const tb_data_registry *const registry = (const tb_data_registry *)context;
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_vfs *const vfs = tb_vfs_create(NULL);
    const tb_data_stage stage = data_tool_stage_of[data_tool_stage];
    const tb_project_options options = {.stage = stage, .development = !data_tool_release};
    tb_project *project = NULL;
    int status = EXIT_FAILURE;

    (void)outcome;
    if (tb_project_load(registry, data_tool_project, &options, &project, diagnostics) !=
        TB_PROJECT_OK)
    {
        goto cleanup;
    }
    if (tb_project_mount(project, vfs, NULL, diagnostics) != TB_PROJECT_OK)
    {
        goto cleanup;
    }
    if (tb_project_check(project, vfs, stage, diagnostics) != TB_PROJECT_OK)
    {
        goto cleanup;
    }
    (void)tb_fmt_print("badger-data: %s (%s) is ready to %s; it starts in %s\n",
                       tb_project_name(project), tb_project_id(project),
                       data_tool_stages[data_tool_stage], tb_project_start_scene(project));
    status = EXIT_SUCCESS;
cleanup:
    data_tool_print(diagnostics);
    tb_project_destroy(project);
    tb_vfs_destroy(vfs);
    tb_data_diagnostics_destroy(diagnostics);
    return status;
}

static const tb_cli_option data_tool_project_options[] = {
    {.long_name = "stage",
     .help = "What the project is checked for: edit, run, or export, which needs more.",
     .choice = &data_tool_stage,
     .choices = data_tool_stages,
     .choice_count = TB_CLI_COUNT_OF(data_tool_stages)},
    {.long_name = "release",
     .help = "Mount the project's packages, as a release does, rather than its directories.",
     .flag = &data_tool_release},
    {.name = "DIRECTORY",
     .help = "The project's directory, which holds project.json; an absolute path.",
     .required = true,
     .text = &data_tool_project},
};

static const tb_cli_option data_tool_check_options[] = {
    {.long_name = "stage",
     .help = "What the files are checked for: edit, run, or export, which needs more.",
     .choice = &data_tool_stage,
     .choices = data_tool_stages,
     .choice_count = TB_CLI_COUNT_OF(data_tool_stages)},
    {.long_name = "mount",
     .name = "POINT=DIRECTORY",
     .help = "Mount a directory, as Game=assets/Content, so that every file a "
             "reference names must be there. May be given more than once.",
     .texts = data_tool_mounts,
     .capacity = DATA_TOOL_MOST_MOUNTS,
     .count = &data_tool_mount_count},
    {.name = "FILE",
     .help = "Project and scene files.",
     .required = true,
     .texts = data_tool_files,
     .capacity = DATA_TOOL_MOST_FILES,
     .count = &data_tool_file_count},
};

static const tb_cli_option data_tool_format_options[] = {
    {.long_name = "check",
     .help = "Change nothing; fail when a file is not in its full, deterministic form.",
     .flag = &data_tool_check_only},
    {.name = "FILE",
     .help = "Project and scene files.",
     .required = true,
     .texts = data_tool_files,
     .capacity = DATA_TOOL_MOST_FILES,
     .count = &data_tool_file_count},
};

static const tb_cli_option data_tool_schema_options[] = {
    {.long_name = "output",
     .name = "DIRECTORY",
     .help = "Where the schemas are written; the current directory by default.",
     .text = &data_tool_output},
};

static const tb_cli_command data_tool_commands[] = {
    {.name = "check",
     .summary = "Check files, reporting every error and warning.",
     .options = data_tool_check_options,
     .option_count = TB_CLI_COUNT_OF(data_tool_check_options),
     .run = data_tool_check},
    {.name = "format",
     .summary = "Write files in full: every key, defaults included, migrated.",
     .options = data_tool_format_options,
     .option_count = TB_CLI_COUNT_OF(data_tool_format_options),
     .run = data_tool_format},
    {.name = "project",
     .summary = "Check a project and every scene it reaches, its content mounted.",
     .options = data_tool_project_options,
     .option_count = TB_CLI_COUNT_OF(data_tool_project_options),
     .run = data_tool_check_project},
    {.name = "schema",
     .summary = "Write the JSON Schemas of the project and scene formats.",
     .options = data_tool_schema_options,
     .option_count = TB_CLI_COUNT_OF(data_tool_schema_options),
     .run = data_tool_schema},
};

static const tb_cli_command data_tool_program = {
    .name = "badger-data",
    .description = "Check project and scene files, write them in their full form, and write the "
                   "schemas an editor reads. See docs/data-model.md.\n\n",
    .version = TB_VERSION_STRING,
    .commands = data_tool_commands,
    .command_count = TB_CLI_COUNT_OF(data_tool_commands),
    .commands_sorted = true,
};

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_data_registry *registry = NULL;
    int status = EXIT_FAILURE;

    tb_crash_catch();
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error("badger-data: the command line could not be read\n");
        return EXIT_FAILURE;
    }
    registry = tb_data_registry_create(NULL);
    if (tb_data_register_engine(registry) == TB_DATA_OK)
    {
        status = tb_cli_run(&data_tool_program, arguments.count, arguments.values, registry);
    }
    tb_data_registry_destroy(registry);
    tb_process_release_arguments(&arguments);
    return status;
}
