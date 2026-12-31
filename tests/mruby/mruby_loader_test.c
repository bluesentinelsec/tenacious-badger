/* The engine's tests of mruby's bytecode loader (core/load.c): the bytecode
 * badger-mrbc writes loads and runs, and bytecode that is truncated, of
 * another version or corrupted fails to load without reading past what it
 * was given or leaking. The build compiles data/mruby/bytecode/
 * loader_program.rb with badger-mrbc (tests/CMakeLists.txt); the tests
 * damage copies of it. badger-mrbc writes no debug-information section, and
 * its code never puts a 32-bit integer or a null symbol in an irep, so the
 * tests also assemble small images of their own that have them, in the
 * format core/dump.c writes. */
#include "badger/test.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/compile.h>
#include <mruby/debug.h>
#include <mruby/dump.h>
#include <mruby/irep.h>
#include <mruby/opcode.h>
#include <mruby/proc.h>
#include <mruby/string.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* What badger-mrbc made of loader_program.rb; its length is in its header. */
extern const uint8_t tb_mruby_loader_bytecode[];

/* Offset of the binary's size in its header (struct rite_binary_header). */
#define TB_LOADER_BINARY_SIZE_OFFSET 8
/* Offset of the major and minor versions in the header. */
#define TB_LOADER_MAJOR_OFFSET 4
#define TB_LOADER_MINOR_OFFSET 6
/* Random mutations of the compiler's bytecode, for the loader to refuse or
 * read within bounds. */
#define TB_LOADER_MUTATION_ROUNDS 3000
/* Room for an image the tests assemble. */
#define TB_LOADER_IMAGE_CAPACITY 1024

static uint32_t tb_loader_read32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) |
           (uint32_t)bytes[3];
}

static void tb_loader_write32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)(value >> 16);
    bytes[2] = (uint8_t)(value >> 8);
    bytes[3] = (uint8_t)value;
}

static size_t tb_loader_program_size(void)
{
    return tb_loader_read32(tb_mruby_loader_bytecode + TB_LOADER_BINARY_SIZE_OFFSET);
}

/* A copy of exactly `size` bytes, which the caller frees: AddressSanitizer
 * reports a read past its end. */
static uint8_t *tb_loader_copy(const uint8_t *bytes, size_t size)
{
    uint8_t *copy = (uint8_t *)tb_malloc(size == 0 ? 1 : size);
    if (size > 0)
    {
        memcpy(copy, bytes, size);
    }
    return copy;
}

static mrb_state *tb_loader_open(void)
{
    mrb_state *mrb = mrb_open_core(mrb_default_allocf, NULL);
    TB_TEST_REQUIRE(mrb != NULL);
    return mrb;
}

/* Whether bytes load as an irep, which is then released. */
static bool tb_loader_reads(mrb_state *mrb, const uint8_t *bytes, size_t size)
{
    int arena = mrb_gc_arena_save(mrb);
    mrb_irep *irep = mrb_read_irep_buf(mrb, bytes, size);
    bool read = irep != NULL;
    if (read)
    {
        mrb_irep_decref(mrb, irep);
    }
    mrb_gc_arena_restore(mrb, arena);
    return read;
}

/* The result of the program: its pool's integers, float and string, a
 * symbol, a block's total and a rescued message. */
static void tb_loader_expect_program_result(mrb_state *mrb, mrb_value result)
{
    TB_TEST_REQUIRE(mrb->exc == NULL);
    TB_TEST_REQUIRE(mrb_array_p(result));
    TB_TEST_REQUIRE_INT(RARRAY_LEN(result), ==, 7);
    const mrb_value *values = RARRAY_PTR(result);
    TB_TEST_EXPECT(mrb_integer_p(values[0]) && mrb_integer(values[0]) == 1099511627776);
    TB_TEST_EXPECT(mrb_integer_p(values[1]) && mrb_integer(values[1]) == -1099511627776);
    TB_TEST_EXPECT(mrb_float_p(values[2]) && mrb_float(values[2]) == 1.5);
    TB_TEST_REQUIRE(mrb_string_p(values[3]));
    TB_TEST_EXPECT_STRING(mrb_str_to_cstr(mrb, values[3]), ==, "text");
    TB_TEST_EXPECT(mrb_symbol_p(values[4]));
    TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, mrb_symbol(values[4])), ==, "loader_symbol");
    TB_TEST_EXPECT(mrb_integer_p(values[5]) && mrb_integer(values[5]) == 3);
    TB_TEST_REQUIRE(mrb_string_p(values[6]));
    TB_TEST_EXPECT_STRING(mrb_str_to_cstr(mrb, values[6]), ==, "rescued");
}

/* What badger-mrbc writes loads and runs through each entry point. */
TB_TEST(mruby_loader, the_compilers_bytecode_loads_and_runs)
{
    size_t size = tb_loader_program_size();
    mrb_state *mrb = tb_loader_open();
    tb_loader_expect_program_result(mrb, mrb_load_irep_buf(mrb, tb_mruby_loader_bytecode, size));
    tb_loader_expect_program_result(mrb, mrb_load_irep(mrb, tb_mruby_loader_bytecode));

    mrb_ccontext *context = mrb_ccontext_new(mrb);
    tb_loader_expect_program_result(mrb, mrb_load_irep_cxt(mrb, tb_mruby_loader_bytecode, context));
    context->no_exec = TRUE;
    mrb_value proc = mrb_load_irep_buf_cxt(mrb, tb_mruby_loader_bytecode, size, context);
    TB_TEST_REQUIRE(mrb_proc_p(proc));
    tb_loader_expect_program_result(mrb, mrb_load_proc(mrb, mrb_proc_ptr(proc)));
    mrb_ccontext_free(mrb, context);

    mrb_irep *irep = mrb_read_irep(mrb, tb_mruby_loader_bytecode);
    TB_TEST_REQUIRE(irep != NULL);
    TB_TEST_EXPECT_UINT(irep->rlen, >, 0);
    TB_TEST_EXPECT(irep->lv != NULL);
    mrb_irep_decref(mrb, irep);
    mrb_close(mrb);
}

/* A load that fails leaves a ScriptError, and returns nil, or undef from the
 * entry point without a size. */
TB_TEST(mruby_loader, a_failed_load_raises_script_error)
{
    static const uint8_t not_bytecode[32] = "not bytecode at all";
    mrb_state *mrb = tb_loader_open();
    mrb_value result = mrb_load_irep_buf(mrb, not_bytecode, sizeof(not_bytecode));
    TB_TEST_EXPECT(mrb_nil_p(result));
    TB_TEST_REQUIRE(mrb->exc != NULL);
    mrb_value message = mrb_funcall(mrb, mrb_obj_value(mrb->exc), "message", 0);
    mrb->exc = NULL;
    TB_TEST_REQUIRE(mrb_string_p(message));
    TB_TEST_EXPECT_STRING(mrb_str_to_cstr(mrb, message), ==, "irep load error");
    TB_TEST_EXPECT(mrb_undef_p(mrb_load_irep_cxt(mrb, not_bytecode, NULL)));
    TB_TEST_EXPECT(mrb_read_irep_buf(mrb, NULL, 0) == NULL);
    mrb_close(mrb);
}

/* Each damage to the binary header refuses the load. */
TB_TEST(mruby_loader, a_damaged_header_is_refused)
{
    size_t size = tb_loader_program_size();
    mrb_state *mrb = tb_loader_open();
    uint8_t *copy = tb_loader_copy(tb_mruby_loader_bytecode, size);
    TB_TEST_EXPECT(tb_loader_reads(mrb, copy, size));

    TB_TEST_CONTEXT("shorter than a header");
    TB_TEST_EXPECT(!tb_loader_reads(mrb, copy, sizeof(struct rite_binary_header) - 1));
    TB_TEST_CONTEXT("shorter than its stated size");
    TB_TEST_EXPECT(!tb_loader_reads(mrb, copy, size - 1));

    TB_TEST_CONTEXT("another identifier");
    copy[0] = 'X';
    TB_TEST_EXPECT(!tb_loader_reads(mrb, copy, size));
    copy[0] = tb_mruby_loader_bytecode[0];

    TB_TEST_CONTEXT("another major version");
    copy[TB_LOADER_MAJOR_OFFSET + 1] = '9';
    TB_TEST_EXPECT(!tb_loader_reads(mrb, copy, size));
    copy[TB_LOADER_MAJOR_OFFSET + 1] = tb_mruby_loader_bytecode[TB_LOADER_MAJOR_OFFSET + 1];

    TB_TEST_CONTEXT("a newer minor version");
    copy[TB_LOADER_MINOR_OFFSET + 1] = '9';
    TB_TEST_EXPECT(!tb_loader_reads(mrb, copy, size));
    copy[TB_LOADER_MINOR_OFFSET + 1] = tb_mruby_loader_bytecode[TB_LOADER_MINOR_OFFSET + 1];

    TB_TEST_CONTEXT("a section larger than the binary");
    size_t section = sizeof(struct rite_binary_header);
    tb_loader_write32(copy + section + 4, (uint32_t)size);
    TB_TEST_EXPECT(!tb_loader_reads(mrb, copy, size));

    tb_free(copy);
    mrb_close(mrb);
}

/* Cut short anywhere in its irep section, with the binary's and the
 * section's sizes made to agree with the cut, the bytecode is refused,
 * without reading past the cut or leaking. */
TB_TEST(mruby_loader, truncated_bytecode_loads_without_harm)
{
    size_t section = sizeof(struct rite_binary_header);
    size_t section_size = tb_loader_read32(tb_mruby_loader_bytecode + section + 4);
    mrb_state *mrb = tb_loader_open();
    size_t refused = 0;
    size_t cuts = 0;
    for (size_t cut = section + sizeof(struct rite_section_header) + 1;
         cut < section + section_size; cut++)
    {
        uint8_t *copy = tb_loader_copy(tb_mruby_loader_bytecode, cut);
        tb_loader_write32(copy + TB_LOADER_BINARY_SIZE_OFFSET, (uint32_t)cut);
        tb_loader_write32(copy + section + 4, (uint32_t)(cut - section));
        cuts += 1;
        if (!tb_loader_reads(mrb, copy, cut))
        {
            refused += 1;
        }
        tb_free(copy);
    }
    TB_TEST_EXPECT_UINT(refused, ==, cuts);
    mrb_close(mrb);
}

/* An image the tests assemble, and where its fields of interest lie. */
typedef struct tb_loader_image
{
    uint8_t bytes[TB_LOADER_IMAGE_CAPACITY];
    size_t length;
    size_t section;
} tb_loader_image;

static void tb_loader_put(tb_loader_image *image, const void *bytes, size_t count)
{
    TB_TEST_REQUIRE_UINT(count, <=, sizeof(image->bytes) - image->length);
    memcpy(image->bytes + image->length, bytes, count);
    image->length += count;
}

static void tb_loader_put8(tb_loader_image *image, uint8_t value)
{
    tb_loader_put(image, &value, 1);
}

static void tb_loader_put16(tb_loader_image *image, uint16_t value)
{
    uint8_t bytes[2] = {(uint8_t)(value >> 8), (uint8_t)value};
    tb_loader_put(image, bytes, sizeof(bytes));
}

static void tb_loader_put32(tb_loader_image *image, uint32_t value)
{
    uint8_t bytes[4] = {0};
    tb_loader_write32(bytes, value);
    tb_loader_put(image, bytes, sizeof(bytes));
}

static void tb_loader_put_text(tb_loader_image *image, const char *text)
{
    tb_loader_put(image, text, tb_str_length(text));
}

static void tb_loader_begin_image(tb_loader_image *image)
{
    image->length = 0;
    tb_loader_put_text(image, RITE_BINARY_IDENT RITE_BINARY_FORMAT_VER);
    tb_loader_put32(image, 0);
    tb_loader_put_text(image, RITE_COMPILER_NAME RITE_COMPILER_VERSION);
}

/* Starts a section; its size is written when the next begins or the image
 * ends. */
static void tb_loader_begin_section(tb_loader_image *image, const char ident[4])
{
    image->section = image->length;
    tb_loader_put(image, ident, 4);
    tb_loader_put32(image, 0);
}

static void tb_loader_end_section(tb_loader_image *image)
{
    tb_loader_write32(image->bytes + image->section + 4,
                      (uint32_t)(image->length - image->section));
}

static size_t tb_loader_end_image(tb_loader_image *image)
{
    tb_loader_begin_section(image, RITE_BINARY_EOF);
    tb_loader_end_section(image);
    tb_loader_write32(image->bytes + TB_LOADER_BINARY_SIZE_OFFSET, (uint32_t)image->length);
    return image->length;
}

/* An irep record that loads pool entry 0 into register 1, as a number or
 * as a string, and returns it. */
static void tb_loader_put_code(tb_loader_image *image, uint16_t nlocals, uint16_t children,
                               uint8_t load)
{
    const uint8_t iseq[] = {load, 1, 0, OP_RETURN, 1, OP_STOP};
    tb_loader_put32(image, 0);
    tb_loader_put16(image, nlocals);
    tb_loader_put16(image, 3);
    tb_loader_put16(image, children);
    tb_loader_put16(image, 0);
    tb_loader_put32(image, sizeof(iseq));
    tb_loader_put(image, iseq, sizeof(iseq));
}

static void tb_loader_put_record(tb_loader_image *image, uint16_t nlocals, uint16_t children)
{
    tb_loader_put_code(image, nlocals, children, OP_LOADL);
}

static void tb_loader_begin_irep_section(tb_loader_image *image)
{
    tb_loader_begin_section(image, RITE_SECTION_IREP_IDENT);
    tb_loader_put_text(image, RITE_VM_VER);
}

/* One irep with one pool entry, written by the caller, and no symbols. */
static size_t tb_loader_pool_image(tb_loader_image *image, uint8_t type, const void *data,
                                   size_t count)
{
    tb_loader_begin_image(image);
    tb_loader_begin_irep_section(image);
    tb_loader_put_code(image, 1, 0, type == IREP_TT_STR ? OP_STRING : OP_LOADL);
    tb_loader_put16(image, 1);
    tb_loader_put8(image, type);
    tb_loader_put(image, data, count);
    tb_loader_put16(image, 0);
    tb_loader_end_section(image);
    return tb_loader_end_image(image);
}

static mrb_value tb_loader_run(mrb_state *mrb, const tb_loader_image *image, size_t size)
{
    mrb_value result = mrb_load_irep_buf(mrb, image->bytes, size);
    TB_TEST_EXPECT(mrb->exc == NULL);
    mrb->exc = NULL;
    return result;
}

/* Each kind of constant the pool holds loads as its value. */
TB_TEST(mruby_loader, each_kind_of_pool_constant_loads)
{
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;

    static const uint8_t int32[] = {0xff, 0xfe, 0xee, 0x90};
    mrb_value value = tb_loader_run(
        mrb, &image, tb_loader_pool_image(&image, IREP_TT_INT32, int32, sizeof(int32)));
    TB_TEST_EXPECT(mrb_integer_p(value) && mrb_integer(value) == -70000);

    static const uint8_t int64[] = {0x00, 0x00, 0x00, 0x01, 0x23, 0x45, 0x67, 0x89};
    value = tb_loader_run(mrb, &image,
                          tb_loader_pool_image(&image, IREP_TT_INT64, int64, sizeof(int64)));
    TB_TEST_EXPECT(mrb_integer_p(value) && mrb_integer(value) == 0x123456789);

    /* 2.5, as the dump writes a double: little-endian. */
    static const uint8_t float64[] = {0, 0, 0, 0, 0, 0, 0x04, 0x40};
    value = tb_loader_run(mrb, &image,
                          tb_loader_pool_image(&image, IREP_TT_FLOAT, float64, sizeof(float64)));
    TB_TEST_EXPECT(mrb_float_p(value) && mrb_float(value) == 2.5);

    static const uint8_t string[] = {0, 4, 'p', 'o', 'o', 'l', 0};
    value = tb_loader_run(mrb, &image,
                          tb_loader_pool_image(&image, IREP_TT_STR, string, sizeof(string)));
    TB_TEST_REQUIRE(mrb_string_p(value));
    TB_TEST_EXPECT_STRING(mrb_str_to_cstr(mrb, value), ==, "pool");

    /* A big integer loads, though without bigint support it cannot run. */
    static const uint8_t bigint[] = {3, 10, '1', '2', '3'};
    size_t size = tb_loader_pool_image(&image, IREP_TT_BIGINT, bigint, sizeof(bigint));
    mrb_irep *irep = mrb_read_irep_buf(mrb, image.bytes, size);
    TB_TEST_REQUIRE(irep != NULL);
    TB_TEST_EXPECT_UINT(irep->plen, ==, 1);
    TB_TEST_EXPECT_UINT(irep->pool[0].tt, ==, IREP_TT_BIGINT);
    mrb_irep_decref(mrb, irep);

    TB_TEST_CONTEXT("a pool entry of no known kind");
    static const uint8_t nothing[] = {0};
    size = tb_loader_pool_image(&image, 0x7f, nothing, sizeof(nothing));
    TB_TEST_EXPECT(!tb_loader_reads(mrb, image.bytes, size));
    mrb_close(mrb);
}

/* Cut anywhere in a pool entry of each kind, the irep is refused. */
TB_TEST(mruby_loader, a_cut_pool_constant_is_refused)
{
    static const uint8_t int32[] = {0, 0, 0, 1};
    static const uint8_t int64[] = {0, 0, 0, 1, 0, 0, 0, 2};
    static const uint8_t float64[] = {0, 0, 0, 0, 0, 0, 0x04, 0x40};
    static const uint8_t string[] = {0, 40, 'p', 'o', 'o', 'l'};
    static const uint8_t bigint[] = {40, 10, '1', '2', '3'};
    static const struct
    {
        uint8_t type;
        const uint8_t *data;
        size_t count;
    } entries[] = {
        {IREP_TT_INT32, int32, sizeof(int32)},     {IREP_TT_INT64, int64, sizeof(int64)},
        {IREP_TT_FLOAT, float64, sizeof(float64)}, {IREP_TT_STR, string, sizeof(string)},
        {IREP_TT_BIGINT, bigint, sizeof(bigint)},
    };
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(entries); index++)
    {
        TB_TEST_CONTEXT("pool entry of type %u", (unsigned)entries[index].type);
        /* A record whose pool entry crosses the loader's bound, with no
         * sections after. The loader bounds the irep section a section
         * header past where the binary ends, so the binary ends that much
         * before the entry's last byte. */
        tb_loader_begin_image(&image);
        tb_loader_begin_irep_section(&image);
        tb_loader_put_record(&image, 1, 0);
        tb_loader_put16(&image, 1);
        tb_loader_put8(&image, entries[index].type);
        size_t bound = image.length + entries[index].count - 1;
        size_t cut = bound - sizeof(struct rite_section_irep_header);
        tb_loader_put(&image, entries[index].data, entries[index].count);
        tb_loader_write32(image.bytes + TB_LOADER_BINARY_SIZE_OFFSET, (uint32_t)cut);
        tb_loader_write32(image.bytes + image.section + 4, (uint32_t)(cut - image.section));
        TB_TEST_EXPECT(!tb_loader_reads(mrb, image.bytes, cut));
    }
    mrb_close(mrb);
}

/* A symbol written with the null length is the null symbol. */
TB_TEST(mruby_loader, a_null_symbol_loads_as_zero)
{
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;
    tb_loader_begin_image(&image);
    tb_loader_begin_irep_section(&image);
    tb_loader_put_record(&image, 1, 0);
    tb_loader_put16(&image, 0);
    tb_loader_put16(&image, 2);
    tb_loader_put16(&image, MRB_DUMP_NULL_SYM_LEN);
    tb_loader_put16(&image, 4);
    tb_loader_put(&image, "name", 5);
    tb_loader_end_section(&image);
    size_t size = tb_loader_end_image(&image);
    mrb_irep *irep = mrb_read_irep_buf(mrb, image.bytes, size);
    TB_TEST_REQUIRE(irep != NULL);
    TB_TEST_REQUIRE_UINT(irep->slen, ==, 2);
    TB_TEST_EXPECT_UINT(irep->syms[0], ==, 0);
    TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, irep->syms[1]), ==, "name");
    mrb_irep_decref(mrb, irep);
    mrb_close(mrb);
}

/* Where an assembled image's debug and variable sections lie. */
typedef struct tb_loader_marks
{
    size_t irep_section;
    size_t debug_section;
    size_t debug_record_size;
    size_t debug_line_type;
    size_t debug_child_line_type;
    size_t lv_section;
    size_t lv_index;
    size_t lv_child_index;
    size_t parent_nlocals;
    size_t child_nlocals;
} tb_loader_marks;

/* An image of a parent irep and one child, each with one local variable,
 * with a debug section whose files use a line table of the type given (or
 * no debug section for a type past the last), and a local variable section. */
static size_t tb_loader_debug_image(tb_loader_image *image, int line_type, tb_loader_marks *marks)
{
    *marks = TB_LITERAL(tb_loader_marks){0};
    tb_loader_begin_image(image);
    tb_loader_begin_irep_section(image);
    marks->irep_section = image->section;
    for (int irep = 0; irep < 2; irep++)
    {
        size_t record = image->length;
        tb_loader_put_record(image, 2, irep == 0 ? 1 : 0);
        if (irep == 0)
        {
            marks->parent_nlocals = record + 4;
        }
        else
        {
            marks->child_nlocals = record + 4;
        }
        /* One integer in the pool, and no symbols. */
        tb_loader_put16(image, 1);
        tb_loader_put8(image, IREP_TT_INT32);
        tb_loader_put32(image, (uint32_t)(irep + 1));
        tb_loader_put16(image, 0);
    }
    tb_loader_end_section(image);

    if (line_type <= mrb_debug_line_packed_map)
    {
        tb_loader_begin_section(image, RITE_SECTION_DEBUG_IDENT);
        marks->debug_section = image->section;
        tb_loader_put16(image, 1);
        tb_loader_put16(image, 7);
        tb_loader_put_text(image, "file.rb");
        for (int irep = 0; irep < 2; irep++)
        {
            size_t record = image->length;
            if (irep == 0)
            {
                marks->debug_record_size = record;
            }
            tb_loader_put32(image, 0);
            tb_loader_put16(image, 1);
            tb_loader_put32(image, 0);
            tb_loader_put16(image, 0);
            tb_loader_put32(image, 2);
            if (irep == 0)
            {
                marks->debug_line_type = image->length;
            }
            else
            {
                marks->debug_child_line_type = image->length;
            }
            tb_loader_put8(image, (uint8_t)line_type);
            switch (line_type)
            {
            case mrb_debug_line_ary:
                tb_loader_put16(image, 1);
                tb_loader_put16(image, 2);
                break;
            case mrb_debug_line_flat_map:
                tb_loader_put32(image, 0);
                tb_loader_put16(image, 1);
                tb_loader_put32(image, 3);
                tb_loader_put16(image, 2);
                break;
            default:
                tb_loader_put8(image, 1);
                tb_loader_put8(image, 1);
                break;
            }
            tb_loader_write32(image->bytes + record, (uint32_t)(image->length - record));
        }
        tb_loader_end_section(image);
    }

    tb_loader_begin_section(image, RITE_SECTION_LV_IDENT);
    marks->lv_section = image->section;
    tb_loader_put32(image, 2);
    tb_loader_put16(image, 5);
    tb_loader_put_text(image, "outer");
    tb_loader_put16(image, 5);
    tb_loader_put_text(image, "inner");
    marks->lv_index = image->length;
    tb_loader_put16(image, 0);
    marks->lv_child_index = image->length;
    tb_loader_put16(image, 1);
    tb_loader_end_section(image);
    return tb_loader_end_image(image);
}

/* Debug information of each line table type, and local variable names, load
 * for an irep and its child. */
TB_TEST(mruby_loader, debug_and_variable_sections_load)
{
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;
    tb_loader_marks marks = {0};
    for (int line_type = mrb_debug_line_ary; line_type <= mrb_debug_line_packed_map; line_type++)
    {
        TB_TEST_CONTEXT("line table type %d", line_type);
        size_t size = tb_loader_debug_image(&image, line_type, &marks);
        mrb_irep *irep = mrb_read_irep_buf(mrb, image.bytes, size);
        TB_TEST_REQUIRE(irep != NULL);
        TB_TEST_REQUIRE(irep->debug_info != NULL);
        TB_TEST_REQUIRE_UINT(irep->debug_info->flen, ==, 1);
        const mrb_irep_debug_info_file *file = irep->debug_info->files[0];
        TB_TEST_EXPECT_INT((int)file->line_type, ==, line_type);
        TB_TEST_EXPECT_UINT(file->line_entry_count, ==, 2);
        TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, file->filename_sym), ==, "file.rb");
        TB_TEST_REQUIRE_UINT(irep->rlen, ==, 1);
        TB_TEST_EXPECT(irep->reps[0]->debug_info != NULL);
        TB_TEST_REQUIRE(irep->lv != NULL);
        TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, irep->lv[0]), ==, "outer");
        TB_TEST_REQUIRE(irep->reps[0]->lv != NULL);
        TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, irep->reps[0]->lv[0]), ==, "inner");
        mrb_irep_decref(mrb, irep);
    }
    size_t size = tb_loader_debug_image(&image, mrb_debug_line_ary, &marks);
    mrb_value value = tb_loader_run(mrb, &image, size);
    TB_TEST_EXPECT(mrb_integer_p(value) && mrb_integer(value) == 1);
    mrb_close(mrb);
}

/* A variable name of the null mark is the null symbol. */
TB_TEST(mruby_loader, a_null_variable_name_loads_as_zero)
{
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;
    tb_loader_marks marks = {0};
    size_t size = tb_loader_debug_image(&image, mrb_debug_line_packed_map + 1, &marks);
    image.bytes[marks.lv_index] = 0xff;
    image.bytes[marks.lv_index + 1] = 0xff;
    mrb_irep *irep = mrb_read_irep_buf(mrb, image.bytes, size);
    TB_TEST_REQUIRE(irep != NULL);
    TB_TEST_REQUIRE(irep->lv != NULL);
    TB_TEST_EXPECT_UINT(irep->lv[0], ==, 0);
    mrb_irep_decref(mrb, irep);
    mrb_close(mrb);
}

/* A damage to an assembled image, and what it is. */
typedef void tb_loader_damage(tb_loader_image *image, const tb_loader_marks *marks);

static void tb_loader_unknown_line_type(tb_loader_image *image, const tb_loader_marks *marks)
{
    image->bytes[marks->debug_line_type] = 9;
}

static void tb_loader_unknown_child_line_type(tb_loader_image *image, const tb_loader_marks *marks)
{
    image->bytes[marks->debug_child_line_type] = 9;
}

static void tb_loader_wrong_record_size(tb_loader_image *image, const tb_loader_marks *marks)
{
    uint8_t *field = image->bytes + marks->debug_record_size;
    tb_loader_write32(field, tb_loader_read32(field) + 1);
}

static void tb_loader_longer_debug_section(tb_loader_image *image, const tb_loader_marks *marks)
{
    uint8_t *field = image->bytes + marks->debug_section + 4;
    tb_loader_write32(field, tb_loader_read32(field) + 1);
}

static void tb_loader_longer_lv_section(tb_loader_image *image, const tb_loader_marks *marks)
{
    uint8_t *field = image->bytes + marks->lv_section + 4;
    tb_loader_write32(field, tb_loader_read32(field) + 1);
}

static void tb_loader_unknown_variable(tb_loader_image *image, const tb_loader_marks *marks)
{
    image->bytes[marks->lv_index + 1] = 2;
}

static void tb_loader_no_locals(tb_loader_image *image, const tb_loader_marks *marks)
{
    image->bytes[marks->parent_nlocals + 1] = 0;
}

static void tb_loader_child_without_locals(tb_loader_image *image, const tb_loader_marks *marks)
{
    image->bytes[marks->child_nlocals + 1] = 0;
}

/* The debug section moved before the irep section, by naming the irep
 * section a debug section and the other way round. */
static void tb_loader_debug_first(tb_loader_image *image, const tb_loader_marks *marks)
{
    memcpy(image->bytes + marks->irep_section, RITE_SECTION_DEBUG_IDENT, 4);
}

static void tb_loader_variables_first(tb_loader_image *image, const tb_loader_marks *marks)
{
    memcpy(image->bytes + marks->irep_section, RITE_SECTION_LV_IDENT, 4);
}

/* The variable section renamed a second debug section. */
static void tb_loader_debug_twice(tb_loader_image *image, const tb_loader_marks *marks)
{
    memcpy(image->bytes + marks->lv_section, image->bytes + marks->debug_section, 4);
}

/* Each damage to the debug and variable sections refuses the load. */
TB_TEST(mruby_loader, damaged_debug_and_variable_sections_are_refused)
{
    static const struct
    {
        const char *what;
        tb_loader_damage *damage;
    } damages[] = {
        {"an unknown line table type", tb_loader_unknown_line_type},
        {"an unknown line table type in the child", tb_loader_unknown_child_line_type},
        {"a debug record of the wrong size", tb_loader_wrong_record_size},
        {"a debug section longer than it is", tb_loader_longer_debug_section},
        {"a variable section longer than it is", tb_loader_longer_lv_section},
        {"a variable name past the table", tb_loader_unknown_variable},
        {"variable names for an irep without locals", tb_loader_no_locals},
        {"variable names for a child without locals", tb_loader_child_without_locals},
        {"a debug section before the ireps", tb_loader_debug_first},
        {"a variable section before the ireps", tb_loader_variables_first},
        {"two debug sections", tb_loader_debug_twice},
    };
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;
    tb_loader_marks marks = {0};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(damages); index++)
    {
        TB_TEST_CONTEXT("%s", damages[index].what);
        size_t size = tb_loader_debug_image(&image, mrb_debug_line_flat_map, &marks);
        TB_TEST_EXPECT(tb_loader_reads(mrb, image.bytes, size));
        damages[index].damage(&image, &marks);
        TB_TEST_EXPECT(!tb_loader_reads(mrb, image.bytes, size));
    }
    mrb_close(mrb);
}

/* Cut anywhere in its debug or variable section, with the sizes made to
 * agree with the cut, an image is refused. */
TB_TEST(mruby_loader, a_cut_debug_or_variable_section_is_refused)
{
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;
    tb_loader_marks marks = {0};
    for (int line_type = mrb_debug_line_ary; line_type <= mrb_debug_line_packed_map; line_type++)
    {
        size_t size = tb_loader_debug_image(&image, line_type, &marks);
        size_t ends[] = {marks.lv_section, size - sizeof(struct rite_binary_footer)};
        size_t begins[] = {marks.debug_section, marks.lv_section};
        for (size_t which = 0; which < TB_TEST_COUNT_OF(begins); which++)
        {
            /* A section that ends at its own header is past the last, and
             * not read at all. */
            for (size_t cut = begins[which] + sizeof(struct rite_section_header) + 1;
                 cut < ends[which]; cut++)
            {
                TB_TEST_CONTEXT("line table type %d, cut at %zu", line_type, cut);
                uint8_t *copy = tb_loader_copy(image.bytes, cut);
                tb_loader_write32(copy + TB_LOADER_BINARY_SIZE_OFFSET, (uint32_t)cut);
                tb_loader_write32(copy + begins[which] + 4, (uint32_t)(cut - begins[which]));
                TB_TEST_EXPECT(!tb_loader_reads(mrb, copy, cut));
                tb_free(copy);
            }
        }
    }
    mrb_close(mrb);
}

/* A section of no known kind after the ireps ends the binary: what follows
 * is not read. */
TB_TEST(mruby_loader, an_unknown_section_ends_the_binary)
{
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;
    tb_loader_marks marks = {0};
    size_t size = tb_loader_debug_image(&image, mrb_debug_line_ary, &marks);
    memcpy(image.bytes + marks.debug_section, "XTRA", 4);
    mrb_irep *irep = mrb_read_irep_buf(mrb, image.bytes, size);
    TB_TEST_REQUIRE(irep != NULL);
    TB_TEST_EXPECT(irep->debug_info == NULL);
    TB_TEST_EXPECT(irep->lv == NULL);
    mrb_irep_decref(mrb, irep);
    mrb_close(mrb);
}

/* An irep section too short for its own header is refused. */
TB_TEST(mruby_loader, an_irep_section_shorter_than_its_header_is_refused)
{
    mrb_state *mrb = tb_loader_open();
    tb_loader_image image = TB_ZERO;
    tb_loader_begin_image(&image);
    tb_loader_begin_section(&image, RITE_SECTION_IREP_IDENT);
    tb_loader_put16(&image, 0);
    tb_loader_end_section(&image);
    tb_loader_write32(image.bytes + TB_LOADER_BINARY_SIZE_OFFSET, (uint32_t)image.length);
    TB_TEST_EXPECT(!tb_loader_reads(mrb, image.bytes, image.length));
    mrb_close(mrb);
}

/* Thousands of random mutations of the compiler's bytecode, each loaded from
 * a copy of exactly its length: bytes changed, set to 0 or 0xff, sizes and
 * counts made large, the image cut short. Whatever the loader makes of them,
 * it reads nothing outside the copy (AddressSanitizer checks, in the
 * sanitized tests) and releases everything (the leak check). */
TB_TEST(mruby_loader, mutated_bytecode_never_reads_out_of_bounds)
{
    mrb_state *mrb = tb_loader_open();
    size_t size = tb_loader_program_size();
    uint8_t *mutated = (uint8_t *)tb_malloc(size);
    for (size_t round = 0; round < TB_LOADER_MUTATION_ROUNDS; round++)
    {
        size_t length = size;
        memcpy(mutated, tb_mruby_loader_bytecode, size);
        size_t changes = 1 + (size_t)tb_test_random_below(4);
        for (size_t change = 0; change < changes; change++)
        {
            size_t at = (size_t)tb_test_random_below(length);
            switch (tb_test_random_below(5))
            {
            case 0:
                mutated[at] = (uint8_t)tb_test_random_below(256);
                break;
            case 1:
                mutated[at] = 0xff;
                break;
            case 2:
                mutated[at] = 0;
                break;
            case 3:
                /* The header's size of the binary, kept within what was given. */
                tb_loader_write32(mutated + TB_LOADER_BINARY_SIZE_OFFSET,
                                  (uint32_t)tb_test_random_below(length + 1));
                break;
            default:
                length = at + 1;
                break;
            }
        }
        uint8_t *copy = tb_loader_copy(mutated, length);
        (void)tb_loader_reads(mrb, copy, length);
        tb_free(copy);
    }
    tb_free(mutated);
    mrb_close(mrb);
}
