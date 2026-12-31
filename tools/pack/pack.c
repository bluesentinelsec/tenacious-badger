/* badger-pack: pack files into one package (badger/package.h) and write what
 * a program is built with to carry it: a C source that defines a
 * tb_vfs_archive, and on Windows an object file that holds its bytes, since
 * the compiler there takes no file as it is and is slow with a large array.
 *
 * The same files make the same package on every machine: they are packed in
 * the order of their names, and nothing of when or where is written.
 *
 * cmake/BadgerFiles.cmake runs it (docs/consuming.md). */
#include "badger/cli.h"
#include "badger/crash.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/pack.h"
#include "badger/package.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/text_builder.h"
#include "badger/version.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PACK_MOST_ENTRIES 4096
/* Bytes of one file, at most: what an object file's 32-bit sizes leave room for. */
#define PACK_MOST_BYTES ((size_t)1 << 31)
#define PACK_MOST_LIVE 256
/* Bytes of a key file, at most: its digits, and a line's end or a few. */
#define PACK_KEY_FILE_BYTES 256

static const char *pack_texts[PACK_MOST_ENTRIES] = {0};
static char *pack_names[PACK_MOST_ENTRIES] = {0};
static tb_pack_entry pack_entries[PACK_MOST_ENTRIES] = {{NULL, NULL}};
static size_t pack_entry_count = 0;
static const char *pack_output = NULL;
static const char *pack_source = NULL;
static const char *pack_object = NULL;
static const char *pack_symbol = NULL;
static const char *pack_key_file = NULL;
static const char *pack_key_function = NULL;
static const char *pack_beside = NULL;
static const char *pack_live[PACK_MOST_LIVE] = {0};
static size_t pack_live_count = 0;
static const char *const pack_machines[] = {"x64", "arm64"};
/* IMAGE_FILE_MACHINE_AMD64 and _ARM64. */
static const uint16_t pack_machine_codes[] = {0x8664u, 0xAA64u};
static size_t pack_machine = 0;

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
 * The command line's lists.
 * ------------------------------------------------------------------------- */

/* Each NAME=PATH of the files, split: the names are pack_names, for pack_release(). False,
 * said, for one with no `=`. */
static bool pack_split(void)
{
    for (size_t index = 0; index < pack_entry_count; index++)
    {
        const char *const text = pack_texts[index];
        const size_t equals = tb_str_find_char(text, 0, TB_STR_END, '=');
        if (equals == TB_STR_NOT_FOUND)
        {
            return pack_fail(text, "expected NAME=PATH");
        }
        pack_names[index] = tb_str_sub(NULL, text, 0, equals);
        pack_entries[index].name = pack_names[index];
        pack_entries[index].path = text + equals + 1;
    }
    return true;
}

static void pack_release(void)
{
    for (size_t index = 0; index < pack_entry_count; index++)
    {
        tb_str_free(NULL, pack_names[index]);
        pack_names[index] = NULL;
    }
}

/* The key that a key file holds. False, said. */
static bool pack_read_key(uint8_t key[TB_PACKAGE_KEY_SIZE])
{
    tb_fs_buffer text = {0};
    const tb_fs_result read =
        tb_fs_read_file(pack_view(pack_key_file), NULL, PACK_KEY_FILE_BYTES, &text);
    const bool good =
        read == TB_FS_OK && tb_package_key_from_hex((const char *)text.data, text.length, key);
    tb_fs_buffer_free(&text);
    return good || pack_fail(pack_key_file, "not a key file, of 64 hexadecimal digits");
}

/* ---------------------------------------------------------------------------
 * What a program is built with.
 * ------------------------------------------------------------------------- */

/* Text within a string of C, `layers` deep: 2 for a string of assembly in one of C. Each
 * takes a backslash for a quote and for a backslash. The caller frees. */
static char *pack_escape(const char *text, int layers)
{
    char *escaped = tb_str_dup(NULL, text);
    for (int layer = 0; layer < layers; layer++)
    {
        tb_text_builder built = {0};
        tb_text_builder_init(&built, NULL);
        for (size_t index = 0; escaped[index] != '\0'; index++)
        {
            if (escaped[index] == '\\' || escaped[index] == '"')
            {
                tb_text_builder_append_byte(&built, '\\');
            }
            tb_text_builder_append_byte(&built, escaped[index]);
        }
        tb_str_free(NULL, escaped);
        escaped = tb_text_builder_finish_cstr(&built, NULL);
    }
    return escaped;
}

/* The assembler's own directive, which takes the bytes from the package, where no object
 * file holds them. */
static void pack_write_bytes(tb_text_builder *source)
{
    char *const path = pack_escape(pack_output, 2);
    tb_text_builder_append_format(
        source,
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
    tb_str_free(NULL, path);
}

/* The directories that the program reads where they are. */
static void pack_write_live(tb_text_builder *source)
{
    tb_text_builder_append_format(source,
                                  "static const tb_vfs_live_directory %s_directories[] = {\n",
                                  pack_symbol);
    for (size_t index = 0; index < pack_live_count; index++)
    {
        const size_t equals = tb_str_find_char(pack_live[index], 0, TB_STR_END, '=');
        char *const name = tb_str_sub(NULL, pack_live[index], 0, equals);
        char *const name_escaped = pack_escape(name, 1);
        char *const path_escaped = pack_escape(pack_live[index] + equals + 1, 1);
        tb_text_builder_append_format(source, "    {\"%s\", \"%s\"},\n", name_escaped,
                                      path_escaped);
        tb_str_free(NULL, path_escaped);
        tb_str_free(NULL, name_escaped);
        tb_str_free(NULL, name);
    }
    tb_text_builder_append_format(source, "};\n\n");
}

/* The C source: the archive, and what its parts need. */
static bool pack_write_source(size_t size)
{
    tb_text_builder source = {0};

    tb_text_builder_init(&source, NULL);
    tb_text_builder_append_format(&source, "/* Written by badger-pack. Not edited by hand. */\n"
                                         "#include \"badger/vfs.h\"\n\n");
    if (pack_key_function != NULL)
    {
        tb_text_builder_append_format(&source, "void %s(uint8_t key[32]);\n", pack_key_function);
    }
    if (pack_beside == NULL)
    {
        tb_text_builder_append_format(&source, "extern const unsigned char %s_bytes[];\n",
                                      pack_symbol);
    }
    tb_text_builder_append_format(&source, "extern const tb_vfs_archive %s;\n\n", pack_symbol);
    if (pack_beside == NULL && pack_object == NULL)
    {
        pack_write_bytes(&source);
    }
    if (pack_live_count > 0)
    {
        pack_write_live(&source);
    }
    tb_text_builder_append_format(&source, "const tb_vfs_archive %s = {\n", pack_symbol);
    if (pack_beside == NULL)
    {
        tb_text_builder_append_format(&source, "    .bytes = %s_bytes,\n    .size = %zu,\n",
                                      pack_symbol, size);
    }
    else
    {
        char *const beside = pack_escape(pack_beside, 1);
        tb_text_builder_append_format(&source, "    .file = \"%s\",\n", beside);
        tb_str_free(NULL, beside);
    }
    if (pack_key_function != NULL)
    {
        tb_text_builder_append_format(&source, "    .key_function = %s,\n", pack_key_function);
    }
    if (pack_live_count > 0)
    {
        tb_text_builder_append_format(
            &source, "    .directories = %s_directories,\n    .directory_count = %zu,\n",
            pack_symbol, pack_live_count);
    }
    tb_text_builder_append_format(&source, "};\n");
    char *const text = tb_text_builder_finish_cstr(&source, NULL);
    const tb_fs_result result = tb_fs_write_file(pack_view(pack_source), text, tb_str_length(text));
    tb_str_free(NULL, text);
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

static bool pack_write(const tb_pack_options *options)
{
    tb_fs_result result = TB_ZERO;
    tb_stream package = {0};
    tb_pack_report report = {0};
    size_t size = 0;
    const unsigned char *bytes = NULL;
    bool good = false;

    tb_stream_open_buffer(NULL, &package);
    if (!tb_pack_write(options, &package, &report))
    {
        (void)tb_fmt_print_error("badger-pack: error: %s\n", report.problem);
        goto cleanup;
    }
    bytes = tb_stream_buffer_bytes(&package, &size);
    if (size > PACK_MOST_BYTES)
    {
        /* coverage-off: a package of 2 GiB is more than a test writes */
        (void)pack_fail(pack_output, "over 2 GiB, more than a program can carry");
        goto cleanup;
        /* coverage-on */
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
        (void)tb_fmt_print("Packed %zu files into %zu bytes\n", report.files, size);
    }
cleanup:
    (void)tb_stream_close(&package);
    return good;
}

/* What the options ask together that no one of them can check. False, said. */
static bool pack_check(void)
{
    if ((pack_source != NULL || pack_object != NULL) && pack_symbol == NULL)
    {
        return pack_fail("--source and --object", "they need --symbol");
    }
    if ((pack_key_file != NULL) != (pack_key_function != NULL) && pack_source != NULL)
    {
        return pack_fail("--key-file and --key-function", "a program needs both, or neither");
    }
    if (pack_beside != NULL && pack_object != NULL)
    {
        return pack_fail("--beside", "--object holds the bytes in the program");
    }
    for (size_t index = 0; index < pack_live_count; index++)
    {
        if (tb_str_find_char(pack_live[index], 0, TB_STR_END, '=') == TB_STR_NOT_FOUND)
        {
            return pack_fail(pack_live[index], "expected NAME=PATH");
        }
    }
    return true;
}

static int pack_main(const tb_cli_outcome *outcome, void *context)
{
    uint8_t key[TB_PACKAGE_KEY_SIZE] = {0};
    tb_pack_options options = {0};

    (void)outcome;
    (void)context;
    if (!pack_check())
    {
        return TB_CLI_EXIT_USAGE;
    }
    options.entries = pack_entries;
    options.entry_count = pack_entry_count;
    options.key = pack_key_file != NULL ? key : NULL;
    const bool good = pack_split() && (pack_key_file == NULL || pack_read_key(key)) &&
                      pack_write(&options);
    pack_release();
    return good ? EXIT_SUCCESS : EXIT_FAILURE;
}

static const tb_cli_option pack_options[] = {
    {.name = "NAME=PATH",
     .help = "A file, and its name in the package; or a directory, whose files are packed under "
             "NAME, or at the package's root where NAME is empty: =assets. With none, the package "
             "is empty.",
     .texts = pack_texts,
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
    {.long_name = "key-file",
     .name = "FILE",
     .help = "Obfuscate the package with the key in this file, 64 hexadecimal digits.",
     .text = &pack_key_file},
    {.long_name = "key-function",
     .name = "FUNCTION",
     .help = "The function by which the program gives that key, as tb_add_package_key() in CMake "
             "writes it.",
     .text = &pack_key_function},
    {.long_name = "beside",
     .name = "NAME",
     .help = "The package is a file of this name beside the program, and not in it.",
     .text = &pack_beside},
    {.long_name = "live",
     .name = "NAME=PATH",
     .help = "A directory that the program reads where it is, not packed.",
     .texts = pack_live,
     .capacity = PACK_MOST_LIVE,
     .count = &pack_live_count},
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
