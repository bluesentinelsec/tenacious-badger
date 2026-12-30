/* badger-mrbc: compile Ruby files to mruby bytecode, written as a C array that
 * the engine library compiles in.
 *
 *     badger-mrbc <output.c> <symbol> <file.rb>...
 *
 * The files are compiled as one program, in the order given, as mruby's own
 * mrbc compiles them. The output defines `const uint8_t <symbol>[]`, aligned
 * as mruby's loader wants it, which mrb_load_irep() runs.
 *
 * The build runs it (src/mruby/CMakeLists.txt) to compile mrblib and the gems'
 * Ruby, so it is built for the machine that builds, from the runtime's sources
 * and the engine's core and platform modules; it cannot link the engine
 * library, whose bytecode it makes. */
#include <mruby.h>
#include <mruby/compile.h>
#include <mruby/dump.h>
#include <mruby/internal.h>
#include <mruby/proc.h>

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* A Ruby source larger than this is not one the engine's runtime carries. */
#define MRBC_MAX_SOURCE ((size_t)16 << 20)
/* Bytes written to a line of the array. */
#define MRBC_BYTES_PER_LINE 16
/* Characters a byte takes in the array: "0xff,". */
#define MRBC_CHARACTERS_PER_BYTE 5
/* The alignment mruby's loader reads bytecode at. */
#define MRBC_ALIGNMENT 8

/* The arguments before the files. */
enum
{
    MRBC_ARGUMENT_OUTPUT = 1,
    MRBC_ARGUMENT_SYMBOL,
    MRBC_ARGUMENT_FIRST_FILE,
};

/* The program's files, read in full, and the one the parser reads next. */
typedef struct mrbc_sources
{
    tb_fs_buffer *buffers;
    char **names;
    size_t count;
    size_t next;
} mrbc_sources;

/* The compiler needs neither mrblib nor the gems: it compiles them. The
 * runtime starts both from functions that the engine defines in
 * src/mruby/gems.c, and that are empty here. */
void mrb_init_mrblib(mrb_state *mrb);
void mrb_init_mrbgems(mrb_state *mrb);

void mrb_init_mrblib(mrb_state *mrb)
{
    (void)mrb;
}

void mrb_init_mrbgems(mrb_state *mrb)
{
    (void)mrb;
}

static tb_path_view mrbc_path(const char *path)
{
    tb_path_view view = {path, tb_str_length(path)};
    return view;
}

static bool mrbc_read_sources(mrbc_sources *sources)
{
    for (size_t index = 0; index < sources->count; index++)
    {
        const char *name = sources->names[index];
        tb_fs_result result =
            tb_fs_read_file(mrbc_path(name), NULL, MRBC_MAX_SOURCE, &sources->buffers[index]);
        if (result != TB_FS_OK)
        {
            tb_fmt_print_error("badger-mrbc: cannot read %s: %s\n", name,
                               tb_fs_result_name(result));
            return false;
        }
    }
    return true;
}

static void mrbc_point_parser(struct mrb_parser_state *parser, const mrbc_sources *sources,
                              size_t index)
{
    const tb_fs_buffer *buffer = &sources->buffers[index];
    parser->s = (const char *)buffer->data;
    parser->send = (const char *)buffer->data + buffer->length;
    mrb_parser_set_filename(parser, sources->names[index]);
}

/* Called by the parser at the end of each file: the next file, or -1 after
 * the last. */
static int mrbc_next_source(struct mrb_parser_state *parser)
{
    mrbc_sources *sources = (mrbc_sources *)parser->cxt->partial_data;
    if (sources->next >= sources->count)
    {
        return -1;
    }
    mrbc_point_parser(parser, sources, sources->next);
    sources->next += 1;
    return 0;
}

static mrb_irep *mrbc_compile(mrb_state *mrb, mrbc_sources *sources)
{
    mrb_irep *irep = NULL;
    struct RProc *proc = NULL;
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    struct mrb_parser_state *parser = mrb_parser_new(mrb);
    if (context == NULL || parser == NULL)
    {
        tb_fmt_print_error("badger-mrbc: out of memory\n");
        goto cleanup;
    }
    context->no_exec = true;
    mrb_ccontext_filename(mrb, context, sources->names[0]);
    mrb_ccontext_partial_hook(mrb, context, mrbc_next_source, sources);
    mrbc_point_parser(parser, sources, 0);
    sources->next = 1;
    mrb_parser_parse(parser, context);
    if (parser->nerr > 0)
    {
        tb_fmt_print_error("%s:%d:%d: %s\n", mrb_sym_name(mrb, parser->filename_sym),
                           (int)parser->error_buffer[0].lineno, (int)parser->error_buffer[0].column,
                           parser->error_buffer[0].message);
        goto cleanup;
    }
    proc = mrb_generate_code(mrb, parser);
    if (proc == NULL)
    {
        tb_fmt_print_error("badger-mrbc: %s: code generation failed\n", sources->names[0]);
        goto cleanup;
    }
    irep = proc->body.irep;
cleanup:
    if (parser != NULL)
    {
        mrb_parser_free(parser);
    }
    if (context != NULL)
    {
        mrb_ccontext_free(mrb, context);
    }
    return irep;
}

static const char mrbc_hex[] = "0123456789abcdef";

/* The C source of the array, which the caller releases with tb_free(). */
static char *mrbc_write_c(const char *symbol, const uint8_t *bytes, size_t count, size_t *length)
{
    char *header = tb_fmt_string(NULL,
                                 "/* Generated by badger-mrbc. Do not edit. */\n"
                                 "#include \"badger/language.h\"\n"
                                 "#include <stdint.h>\n"
                                 "\n"
                                 "extern const uint8_t %s[];\n"
                                 "TB_ALIGN_AS(%d) const uint8_t %s[] = {",
                                 symbol, MRBC_ALIGNMENT, symbol);
    static const char footer[] = "\n};\n";
    size_t header_length = tb_str_length(header);
    size_t lines = count / MRBC_BYTES_PER_LINE + 1;
    size_t capacity = header_length + count * MRBC_CHARACTERS_PER_BYTE + lines + sizeof(footer);
    char *source = (char *)tb_malloc(capacity);
    size_t written = 0;
    for (; written < header_length; written++)
    {
        source[written] = header[written];
    }
    tb_free(header);
    for (size_t index = 0; index < count; index++)
    {
        if (index % MRBC_BYTES_PER_LINE == 0)
        {
            source[written++] = '\n';
        }
        source[written++] = '0';
        source[written++] = 'x';
        source[written++] = mrbc_hex[bytes[index] >> 4];
        source[written++] = mrbc_hex[bytes[index] & 0xf];
        source[written++] = ',';
    }
    for (size_t index = 0; index + 1 < sizeof(footer); index++)
    {
        source[written++] = footer[index];
    }
    *length = written;
    return source;
}

static int mrbc_run(const char *output, const char *symbol, mrbc_sources *sources)
{
    int status = EXIT_FAILURE;
    uint8_t *bytecode = NULL;
    size_t bytecode_size = 0;
    char *source = NULL;
    size_t source_length = 0;
    mrb_irep *irep = NULL;
    tb_fs_result result = TB_FS_OK;
    mrb_state *mrb = mrb_open_core(NULL, NULL);
    if (mrb == NULL)
    {
        tb_fmt_print_error("badger-mrbc: cannot open an mruby state\n");
        return EXIT_FAILURE;
    }
    if (!mrbc_read_sources(sources))
    {
        goto cleanup;
    }
    irep = mrbc_compile(mrb, sources);
    if (irep == NULL)
    {
        goto cleanup;
    }
    if (mrb_dump_irep(mrb, irep, 0, &bytecode, &bytecode_size) != MRB_DUMP_OK)
    {
        tb_fmt_print_error("badger-mrbc: cannot write the bytecode of %s\n", symbol);
        goto cleanup;
    }
    source = mrbc_write_c(symbol, bytecode, bytecode_size, &source_length);
    result = tb_fs_write_file(mrbc_path(output), source, source_length);
    if (result != TB_FS_OK)
    {
        tb_fmt_print_error("badger-mrbc: cannot write %s: %s\n", output, tb_fs_result_name(result));
        goto cleanup;
    }
    status = EXIT_SUCCESS;
cleanup:
    tb_free(source);
    if (bytecode != NULL)
    {
        mrb_free(mrb, bytecode);
    }
    mrb_close(mrb);
    return status;
}

int main(int count, char **values)
{
    if (count <= MRBC_ARGUMENT_FIRST_FILE)
    {
        tb_fmt_print_error("usage: badger-mrbc <output.c> <symbol> <file.rb>...\n");
        return EXIT_FAILURE;
    }
    size_t file_count = (size_t)count - MRBC_ARGUMENT_FIRST_FILE;
    mrbc_sources sources = {0};
    sources.buffers = TB_NEW_ARRAY(tb_fs_buffer, file_count);
    sources.names = values + MRBC_ARGUMENT_FIRST_FILE;
    sources.count = file_count;
    int status = mrbc_run(values[MRBC_ARGUMENT_OUTPUT], values[MRBC_ARGUMENT_SYMBOL], &sources);
    for (size_t index = 0; index < file_count; index++)
    {
        tb_fs_buffer_free(&sources.buffers[index]);
    }
    tb_free(sources.buffers);
    return status;
}
