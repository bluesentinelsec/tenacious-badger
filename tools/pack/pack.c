/* badger-pack: pack files into one package (badger/package.h) and write what
 * a program is built with to carry it: a C source that defines a
 * tb_vfs_archive, and on Windows an object file that holds its bytes, since
 * the compiler there takes no file as it is and is slow with a large array.
 *
 * The same files make the same package on every machine: they are packed in
 * the order of their names, and nothing of when or where is written.
 *
 * cmake/BadgerFiles.cmake runs it (docs/consuming.md). */
#include "badger/array.h"
#include "badger/cli.h"
#include "badger/crash.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/package.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/version.h"

#include <stdlib.h>
#include <string.h>

#define PACK_MOST_ENTRIES 4096
/* Bytes of one file, at most: what an object file's 32-bit sizes leave room for. */
#define PACK_MOST_BYTES ((size_t)1 << 31)
#define PACK_NAME_CAPACITY 1024
#define PACK_LEVEL 9

static const char *pack_entries[PACK_MOST_ENTRIES] = {0};
static size_t pack_entry_count = 0;
static const char *pack_output = NULL;
static const char *pack_source = NULL;
static const char *pack_object = NULL;
static const char *pack_symbol = NULL;
static const char *const pack_machines[] = {"x64", "arm64"};
/* IMAGE_FILE_MACHINE_AMD64 and _ARM64. */
static const uint16_t pack_machine_codes[] = {0x8664u, 0xAA64u};
static size_t pack_machine = 0;

/* What is compressed already: deflating it again saves next to nothing, and
 * costs each load an inflation. */
static const char *const pack_compressed[] = {".png", ".jpg", ".jpeg", ".zip", ".gz", ".bpk"};

/* A file to pack; both texts are the list's own. */
typedef struct pack_file
{
    char *name; /* in the package */
    char *path; /* on disk */
} pack_file;

static tb_path_view pack_view(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

static bool pack_fail(const char *what, const char *detail)
{
    (void)tb_fmt_print_error("badger-pack: error: %s: %s\n", what, detail);
    return false;
}

/* ---------------------------------------------------------------------------
 * The files.
 * ------------------------------------------------------------------------- */

static bool pack_collect(tb_array *files, const char *name, const char *path);

/* Everything in a directory, under its name in the package. */
static bool pack_collect_directory(tb_array *files, const char *name, const char *path)
{
    tb_directory directory = {0};
    char child[PACK_NAME_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_result next = tb_directory_open(pack_view(path), &directory);
    bool good = next == TB_FS_OK;

    while (good)
    {
        next = tb_directory_next(&directory, child, sizeof(child), &required);
        if (next != TB_FS_OK)
        {
            break;
        }
        char *const inside =
            name[0] == '\0' ? tb_str_dup(NULL, child) : tb_fmt_string(NULL, "%s/%s", name, child);
        char *const beneath = tb_fmt_string(NULL, "%s/%s", path, child);
        good = pack_collect(files, inside, beneath);
        tb_str_free(NULL, inside);
        tb_str_free(NULL, beneath);
    }
    (void)tb_directory_close(&directory);
    if (good && next != TB_FS_END)
    {
        return pack_fail(path, tb_fs_result_name(next));
    }
    return good || pack_fail(path, "its files could not be packed");
}

/* A file, or everything in a directory. */
static bool pack_collect(tb_array *files, const char *name, const char *path)
{
    tb_fs_info info = TB_ZERO;
    const tb_fs_result found = tb_fs_query(pack_view(path), &info);

    if (found != TB_FS_OK)
    {
        return pack_fail(path, tb_fs_result_name(found));
    }
    if (info.kind == TB_FS_DIRECTORY)
    {
        return pack_collect_directory(files, name, path);
    }
    if (info.kind != TB_FS_REGULAR)
    {
        return pack_fail(path, "neither a file nor a directory");
    }
    const pack_file file = {.name = tb_str_dup(NULL, name), .path = tb_str_dup(NULL, path)};
    (void)tb_array_push(files, &file);
    return true;
}

static int pack_compare(const void *left, const void *right, void *context)
{
    (void)context;
    return tb_str_compare(((const pack_file *)left)->name, ((const pack_file *)right)->name);
}

/* Each NAME=PATH of the command line. */
static bool pack_list(tb_array *files)
{
    for (size_t index = 0; index < pack_entry_count; index++)
    {
        const char *const entry = pack_entries[index];
        const size_t equals = tb_str_find_char(entry, 0, TB_STR_END, '=');
        if (equals == TB_STR_NOT_FOUND)
        {
            return pack_fail(entry, "expected NAME=PATH");
        }
        char *const name = tb_str_sub(NULL, entry, 0, equals);
        const bool good = pack_collect(files, name, entry + equals + 1);
        tb_str_free(NULL, name);
        if (!good)
        {
            return false;
        }
    }
    if (tb_array_length(files) == 0 && pack_entry_count > 0)
    {
        return pack_fail("nothing to pack", "no file was found");
    }
    tb_sort(tb_array_data(files), tb_array_length(files), sizeof(pack_file), pack_compare, NULL);
    return true;
}

static void pack_release(tb_array *files)
{
    for (size_t index = 0; index < tb_array_length(files); index++)
    {
        pack_file *const file = (pack_file *)tb_array_at(files, index);
        tb_str_free(NULL, file->name);
        tb_str_free(NULL, file->path);
    }
    tb_array_destroy(files);
}

/* ---------------------------------------------------------------------------
 * The package.
 * ------------------------------------------------------------------------- */

static int pack_level(const char *name)
{
    for (size_t index = 0; index < TB_CLI_COUNT_OF(pack_compressed); index++)
    {
        if (tb_str_ends_with(name, pack_compressed[index]))
        {
            return 0;
        }
    }
    return PACK_LEVEL;
}

static bool pack_write_package(const tb_array *files, tb_stream *package)
{
    tb_package_writer *writer = NULL;
    tb_package_result result = tb_package_writer_create(package, NULL, NULL, &writer);

    for (size_t index = 0; result == TB_PACKAGE_OK && index < tb_array_length(files); index++)
    {
        const pack_file *const file = (const pack_file *)tb_array_at(files, index);
        tb_fs_buffer bytes = {0};
        const tb_fs_result read =
            tb_fs_read_file(pack_view(file->path), NULL, PACK_MOST_BYTES, &bytes);
        if (read != TB_FS_OK)
        {
            tb_package_writer_destroy(writer);
            return pack_fail(file->path, tb_fs_result_name(read));
        }
        result = tb_package_add(writer, file->name, tb_str_length(file->name), bytes.data,
                                bytes.length, pack_level(file->name));
        tb_fs_buffer_free(&bytes);
        if (result != TB_PACKAGE_OK)
        {
            (void)pack_fail(file->name, tb_package_result_name(result));
        }
    }
    if (result == TB_PACKAGE_OK)
    {
        result = tb_package_writer_finish(writer);
    }
    tb_package_writer_destroy(writer);
    return result == TB_PACKAGE_OK;
}

/* ---------------------------------------------------------------------------
 * What a program is built with.
 * ------------------------------------------------------------------------- */

/* A path within a string of assembly within a string of C: each layer takes a
 * backslash for a quote and for a backslash. */
static char *pack_escape(const char *path)
{
    const size_t length = tb_str_length(path);
    char *const escaped = (char *)tb_calloc(length * 4 + 1, 1);
    size_t used = 0;

    for (size_t index = 0; index < length; index++)
    {
        if (path[index] == '\\' || path[index] == '"')
        {
            memcpy(escaped + used, "\\\\\\", 3);
            used += 3;
        }
        escaped[used] = path[index];
        used++;
    }
    return escaped;
}

/* The C source: the archive, and, where no object file holds its bytes, the
 * assembler's own directive that takes them from the package. */
static bool pack_write_source(size_t size)
{
    char *const path = pack_escape(pack_output);
    char *const carried = tb_fmt_string(
        NULL,
        "#if defined(__APPLE__)\n"
        "__asm__(\".pushsection __TEXT,__const\\n.private_extern _%s_bytes\\n\"\n"
        "        \".globl _%s_bytes\\n.p2align 4\\n_%s_bytes:\\n\"\n"
        "        \".incbin \\\"%s\\\"\\n.popsection\\n\");\n"
        "#else\n"
        "__asm__(\".pushsection .rodata,\\\"a\\\"\\n.hidden %s_bytes\\n\"\n"
        "        \".globl %s_bytes\\n.p2align 4\\n%s_bytes:\\n\"\n"
        "        \".incbin \\\"%s\\\"\\n.popsection\\n\");\n"
        "#endif\n\n",
        pack_symbol, pack_symbol, pack_symbol, path, pack_symbol, pack_symbol, pack_symbol, path);
    char *const text =
        tb_fmt_string(NULL,
                      "/* Written by badger-pack. Not edited by hand. */\n"
                      "#include \"badger/vfs.h\"\n\n"
                      "extern const unsigned char %s_bytes[];\n"
                      "extern const tb_vfs_archive %s;\n\n"
                      "%s"
                      "const tb_vfs_archive %s = {.bytes = %s_bytes, .size = %zu};\n",
                      pack_symbol, pack_symbol, pack_object != NULL ? "" : carried, pack_symbol,
                      pack_symbol, size);
    const tb_fs_result result = tb_fs_write_file(pack_view(pack_source), text, tb_str_length(text));

    tb_str_free(NULL, text);
    tb_str_free(NULL, carried);
    tb_free(path);
    return result == TB_FS_OK || pack_fail(pack_source, tb_fs_result_name(result));
}

static void pack_put16(unsigned char *at, uint32_t value)
{
    at[0] = (unsigned char)(value & 0xFFu);
    at[1] = (unsigned char)(value >> 8 & 0xFFu);
}

static void pack_put32(unsigned char *at, uint32_t value)
{
    pack_put16(at, value & 0xFFFFu);
    pack_put16(at + 2, value >> 16);
}

/* The parts of a COFF object file, in bytes (the PE format's specification). */
#define PACK_COFF_HEADER 20u
#define PACK_COFF_SECTION 40u
#define PACK_COFF_SYMBOL 18u
/* Read-only initialized data, on a boundary of 16 bytes. */
#define PACK_COFF_RDATA 0x40500040u
#define PACK_COFF_EXTERNAL 2u

/* A COFF object file of one read-only section, the package, and the one
 * symbol where it begins. */
static bool pack_write_object(const unsigned char *bytes, size_t size)
{
    const size_t data = PACK_COFF_HEADER + PACK_COFF_SECTION;
    char *const name = tb_fmt_string(NULL, "%s_bytes", pack_symbol);
    const size_t name_size = tb_str_length(name) + 1;
    const size_t total = data + size + PACK_COFF_SYMBOL + 4 + name_size;
    unsigned char *const object = (unsigned char *)tb_calloc(total, 1);
    unsigned char *const section = object + PACK_COFF_HEADER;
    unsigned char *const symbol = object + data + size;
    unsigned char *const strings = symbol + PACK_COFF_SYMBOL;

    pack_put16(object, pack_machine_codes[pack_machine]);
    pack_put16(object + 2, 1);                       /* sections */
    pack_put32(object + 8, (uint32_t)(data + size)); /* where the symbols are */
    pack_put32(object + 12, 1);                      /* symbols */
    memcpy(section, ".rdata", 6);
    pack_put32(section + 16, (uint32_t)size);
    pack_put32(section + 20, (uint32_t)data);
    pack_put32(section + 36, PACK_COFF_RDATA);
    memcpy(object + data, bytes, size);
    /* The name is in the strings after the symbols, the first there. */
    pack_put32(symbol + 4, 4);
    pack_put16(symbol + 12, 1); /* in the first section */
    symbol[16] = PACK_COFF_EXTERNAL;
    pack_put32(strings, (uint32_t)(4 + name_size));
    memcpy(strings + 4, name, name_size);
    const tb_fs_result result = tb_fs_write_file(pack_view(pack_object), object, total);
    tb_free(object);
    tb_str_free(NULL, name);
    return result == TB_FS_OK || pack_fail(pack_object, tb_fs_result_name(result));
}

static bool pack_write(const tb_array *files)
{
    tb_fs_result result = TB_ZERO;
    tb_stream package = {0};
    size_t size = 0;
    const unsigned char *bytes = NULL;
    bool good = false;

    tb_stream_open_buffer(NULL, &package);
    if (!pack_write_package(files, &package))
    {
        goto cleanup;
    }
    bytes = tb_stream_buffer_bytes(&package, &size);
    if (size > PACK_MOST_BYTES)
    {
        (void)pack_fail(pack_output, "over 2 GiB, more than a program can carry");
        goto cleanup;
    }
    result = tb_fs_write_file(pack_view(pack_output), bytes, size);
    if (result != TB_FS_OK)
    {
        (void)pack_fail(pack_output, tb_fs_result_name(result));
        goto cleanup;
    }
    good = (pack_object == NULL || pack_write_object(bytes, size)) &&
           (pack_source == NULL || pack_write_source(size));
    if (good)
    {
        (void)tb_fmt_print("Packed %zu files into %zu bytes\n", tb_array_length(files), size);
    }
cleanup:
    (void)tb_stream_close(&package);
    return good;
}

static int pack_main(const tb_cli_outcome *outcome, void *context)
{
    tb_array *const files = TB_ARRAY_CREATE(NULL, pack_file);
    int status = EXIT_FAILURE;

    (void)outcome;
    (void)context;
    if ((pack_source != NULL || pack_object != NULL) && pack_symbol == NULL)
    {
        (void)pack_fail("--source and --object", "they need --symbol");
        status = TB_CLI_EXIT_USAGE;
    }
    else if (pack_list(files) && pack_write(files))
    {
        status = EXIT_SUCCESS;
    }
    pack_release(files);
    return status;
}

static const tb_cli_option pack_options[] = {
    {.name = "NAME=PATH",
     .help = "A file, and its name in the package; or a directory, whose files are packed under "
             "NAME, or at the package's root where NAME is empty: =assets. With none, the package "
             "is empty.",
     .texts = pack_entries,
     .capacity = PACK_MOST_ENTRIES,
     .count = &pack_entry_count},
    {.long_name = "output",
     .name = "FILE",
     .help = "The package to write.",
     .required = true,
     .text = &pack_output},
    {.long_name = "source",
     .name = "FILE",
     .help = "Write a C source that defines SYMBOL, a tb_vfs_archive of the package.",
     .text = &pack_source},
    {.long_name = "object",
     .name = "FILE",
     .help = "Write a COFF object file that holds the package's bytes, for a compiler that "
             "cannot take them from the package itself: Microsoft's.",
     .text = &pack_object},
    {.long_name = "machine",
     .help = "What the object file is for.",
     .choice = &pack_machine,
     .choices = pack_machines,
     .choice_count = TB_CLI_COUNT_OF(pack_machines)},
    {.long_name = "symbol",
     .name = "SYMBOL",
     .help = "The archive's name in C.",
     .text = &pack_symbol},
};

static const tb_cli_command pack_program = {
    .name = "badger-pack",
    .description = "Pack files into one package, and write what a program is built with to carry "
                   "it, so that the program is one file.\n\n",
    .epilog = "In CMake, badger_target_files() runs it. See docs/consuming.md.\n\n",
    .version = TB_VERSION_STRING,
    .options = pack_options,
    .option_count = TB_CLI_COUNT_OF(pack_options),
    .run = pack_main,
};

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    int status = EXIT_FAILURE;

    tb_crash_catch();
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error("badger-pack: the command line could not be read\n");
        return EXIT_FAILURE;
    }
    status = tb_cli_run(&pack_program, arguments.count, arguments.values, NULL);
    tb_process_release_arguments(&arguments);
    return status;
}
