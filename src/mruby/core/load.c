/*
** load.c - mruby binary loader
**
** See Copyright Notice in mruby.h
*/

#include <mruby.h>
#include <mruby/data.h>
#include <mruby/debug.h>
#include <mruby/dump.h>
#include <mruby/endian.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/irep.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <string.h>

#if SIZE_MAX < UINT32_MAX
#error size_t must be at least 32 bits wide
#endif

#define DEFINE_READ_IREP_FUNC(funcdecl, basecall)                                                  \
    funcdecl                                                                                       \
    {                                                                                              \
        int ai = mrb_gc_arena_save(mrb);                                                           \
        struct RProc *proc = basecall;                                                             \
        struct mrb_irep *irep = (mrb_irep *)(proc ? proc->body.irep : NULL);                       \
        if (irep)                                                                                  \
            proc->body.irep = NULL;                                                                \
        mrb_gc_arena_restore(mrb, ai);                                                             \
        return irep;                                                                               \
    }

static double str_to_double(const char *p)
{
    /* dump IEEE754 little endian binary */
    union {
        char s[sizeof(double)];
        double f;
    } u;

    if (littleendian)
    {
        memcpy(u.s, p, sizeof(double));
    }
    else
    {
        size_t i;
        for (i = 0; i < sizeof(double); i++)
        {
            u.s[i] = p[sizeof(double) - i - 1];
        }
    }
    return u.f;
}

/*
 * Bytecode is untrusted input: a package, or a file a mod put in the game's
 * directory. Every read goes through a reader that knows how many bytes
 * remain, so damaged bytecode fails to load instead of being read past its
 * end. (Running bytecode is another matter: the VM trusts the instructions
 * it is given. docs/scripting.md says which bytecode the engine loads.)
 */
typedef struct load_reader
{
    const uint8_t *at;
    size_t left;
} load_reader;

static load_reader load_reader_of(const uint8_t *bytes, size_t length)
{
    load_reader reader = {bytes, length};
    return reader;
}

/* The next `count` bytes, or NULL when fewer remain. */
static const uint8_t *load_take(load_reader *reader, size_t count)
{
    if (count > reader->left)
    {
        return NULL;
    }
    const uint8_t *taken = reader->at;
    reader->at += count;
    reader->left -= count;
    return taken;
}

static mrb_bool load_u8(load_reader *reader, uint8_t *value)
{
    const uint8_t *bytes = load_take(reader, sizeof(uint8_t));
    if (bytes == NULL)
    {
        return FALSE;
    }
    *value = bytes[0];
    return TRUE;
}

static mrb_bool load_u16(load_reader *reader, uint16_t *value)
{
    const uint8_t *bytes = load_take(reader, sizeof(uint16_t));
    if (bytes == NULL)
    {
        return FALSE;
    }
    *value = bin_to_uint16(bytes);
    return TRUE;
}

static mrb_bool load_u32(load_reader *reader, uint32_t *value)
{
    const uint8_t *bytes = load_take(reader, sizeof(uint32_t));
    if (bytes == NULL)
    {
        return FALSE;
    }
    *value = bin_to_uint32(bytes);
    return TRUE;
}

/* The pool of an irep: its literals. */
static mrb_bool read_pool(mrb_state *mrb, load_reader *reader, mrb_irep *irep)
{
    uint16_t plen = 0;
    if (!load_u16(reader, &plen))
    {
        return FALSE;
    }
    if (plen == 0)
    {
        return TRUE;
    }
    /* the pool count is 16-bit, so the pool's size cannot overflow */
    mrb_static_assert(UINT16_MAX <= SIZE_MAX / sizeof(mrb_irep_pool));
    mrb_irep_pool *pool = (mrb_irep_pool *)mrb_calloc(mrb, sizeof(mrb_irep_pool), plen);
    irep->pool = pool;
    for (uint16_t i = 0; i < plen; i++)
    {
        uint8_t tt = 0;
        if (!load_u8(reader, &tt))
        {
            return FALSE;
        }
        switch (tt)
        { /* pool data */
        case IREP_TT_INT32: {
            uint32_t value = 0;
            if (!load_u32(reader, &value))
            {
                return FALSE;
            }
            pool[i].tt = IREP_TT_INT64;
            pool[i].u.i64 = (int64_t)(int32_t)value;
        }
        break;
        case IREP_TT_INT64: {
            uint32_t high = 0;
            uint32_t low = 0;
            if (!load_u32(reader, &high) || !load_u32(reader, &low))
            {
                return FALSE;
            }
            pool[i].tt = tt;
            pool[i].u.i64 = (int64_t)(((uint64_t)high << 32) | low);
        }
        break;
        case IREP_TT_FLOAT: {
            const uint8_t *bytes = load_take(reader, sizeof(double));
            if (bytes == NULL)
            {
                return FALSE;
            }
            pool[i].tt = tt;
            pool[i].u.f = str_to_double((const char *)bytes);
        }
        break;
        case IREP_TT_STR: {
            uint16_t length = 0;
            const uint8_t *bytes = NULL;
            /* The string, and the terminator the writer puts after it. */
            if (!load_u16(reader, &length) ||
                (bytes = load_take(reader, (size_t)length + 1)) == NULL)
            {
                return FALSE;
            }
            char *copy = (char *)mrb_malloc(mrb, (size_t)length + 1);
            memcpy(copy, bytes, length);
            copy[length] = '\0';
            pool[i].tt = ((uint32_t)length << 2) | IREP_TT_STR;
            pool[i].u.str = copy;
        }
        break;
        case IREP_TT_BIGINT: {
            /* Kept as the writer wrote it: a length byte, a base byte and
             * the digits. Running it needs a gem the engine does not carry. */
            if (reader->left == 0)
            {
                return FALSE;
            }
            size_t length = (size_t)reader->at[0] + 2;
            const uint8_t *bytes = load_take(reader, length);
            if (bytes == NULL)
            {
                return FALSE;
            }
            char *copy = (char *)mrb_malloc(mrb, length);
            memcpy(copy, bytes, length);
            pool[i].tt = IREP_TT_BIGINT;
            pool[i].u.str = copy;
        }
        break;
        default:
            return FALSE;
        }
        irep->plen = (uint16_t)(i + 1);
    }
    return TRUE;
}

/* The symbols an irep names. */
static mrb_bool read_syms(mrb_state *mrb, load_reader *reader, mrb_irep *irep)
{
    uint16_t slen = 0;
    if (!load_u16(reader, &slen))
    {
        return FALSE;
    }
    if (slen == 0)
    {
        return TRUE;
    }
    int ai = mrb_gc_arena_save(mrb);
    mrb_sym *syms = (mrb_sym *)mrb_calloc(mrb, slen, sizeof(mrb_sym));
    irep->syms = syms;
    irep->slen = slen;
    for (uint16_t i = 0; i < slen; i++)
    {
        uint16_t length = 0;
        if (!load_u16(reader, &length))
        {
            return FALSE;
        }
        if (length == MRB_DUMP_NULL_SYM_LEN)
        {
            syms[i] = 0;
            continue;
        }
        /* The name, and its terminator. */
        const uint8_t *name = load_take(reader, (size_t)length + 1);
        if (name == NULL)
        {
            return FALSE;
        }
        syms[i] = mrb_intern(mrb, (const char *)name, length);
        mrb_gc_arena_restore(mrb, ai);
    }
    return TRUE;
}

/* One irep, without its children. */
static mrb_bool read_irep_record_1(mrb_state *mrb, load_reader *reader, mrb_irep **irepp)
{
    mrb_irep *irep = mrb_add_irep(mrb);
    *irepp = irep;
    uint32_t record_size = 0;
    uint16_t clen = 0;
    uint32_t ilen = 0;
    if (!load_u32(reader, &record_size) || !load_u16(reader, &irep->nlocals) ||
        !load_u16(reader, &irep->nregs) || !load_u16(reader, &irep->rlen) ||
        !load_u16(reader, &clen) || !load_u32(reader, &ilen))
    {
        return FALSE;
    }
    if (ilen > 0)
    {
        /* Both counts are below 2^32, and size_t is 64 bits wide where it
         * matters; the reader refuses a length longer than what is left. */
        if ((uint64_t)ilen + (uint64_t)clen * sizeof(struct mrb_irep_catch_handler) > SIZE_MAX)
        {
            return FALSE;
        }
        size_t data_len =
            sizeof(mrb_code) * ilen + sizeof(struct mrb_irep_catch_handler) * (size_t)clen;
        mrb_static_assert(sizeof(struct mrb_irep_catch_handler) == 13);
        const uint8_t *data = load_take(reader, data_len);
        if (data == NULL)
        {
            return FALSE;
        }
        irep->iseq = (mrb_code *)mrb_malloc(mrb, data_len);
        memcpy(irep->iseq, data, data_len);
        irep->ilen = ilen;
        irep->clen = clen;
    }
    return read_pool(mrb, reader, irep) && read_syms(mrb, reader, irep);
}

/* An irep and its children, each after it. */
static mrb_bool read_irep_record(mrb_state *mrb, load_reader *reader, mrb_irep **irepp)
{
    int ai = mrb_gc_arena_save(mrb);
    mrb_bool readsuccess = read_irep_record_1(mrb, reader, irepp);
    mrb_gc_arena_restore(mrb, ai);
    if (!readsuccess)
    {
        return FALSE;
    }
    mrb_irep *irep = *irepp;
    if (irep->rlen == 0)
    {
        return TRUE;
    }
    /* The children start NULL, so that releasing the irep at any point,
     * after a failed read or a raise, releases those read so far. */
    irep->reps = (mrb_irep **)mrb_calloc(mrb, irep->rlen, sizeof(mrb_irep *));
    for (uint16_t i = 0; i < irep->rlen; i++)
    {
        readsuccess = read_irep_record(mrb, reader, &irep->reps[i]);
        mrb_gc_arena_restore(mrb, ai);
        if (!readsuccess)
        {
            return FALSE;
        }
    }
    return TRUE;
}

static mrb_irep *read_section_irep(mrb_state *mrb, load_reader section, struct RProc **proc)
{
    if (load_take(&section, sizeof(struct rite_section_irep_header)) == NULL)
    {
        return NULL;
    }
    /*
     * This proc object keeps all the data in progress to avoid memory leaks
     * if something goes wrong while reading irep.
     */
    *proc = mrb_proc_new(mrb, NULL);
    mrb_irep **irepp = &(*proc)->body.irep;
    if (read_irep_record(mrb, &section, irepp))
    {
        return *irepp;
    }
    return NULL;
}

/* The lines of one file of an irep's debug information. */
static int read_debug_lines(mrb_state *mrb, load_reader *reader, mrb_irep_debug_info_file *file)
{
    switch (file->line_type)
    {
    case mrb_debug_line_ary: {
        const uint8_t *bytes = load_take(reader, sizeof(uint16_t) * (size_t)file->line_entry_count);
        if (bytes == NULL)
        {
            return MRB_DUMP_GENERAL_FAILURE;
        }
        uint16_t *ary = (uint16_t *)mrb_calloc(mrb, file->line_entry_count, sizeof(uint16_t));
        for (size_t l = 0; l < file->line_entry_count; l++)
        {
            ary[l] = bin_to_uint16(bytes + l * sizeof(uint16_t));
        }
        file->lines.ary = ary;
        return MRB_DUMP_OK;
    }
    case mrb_debug_line_flat_map: {
        size_t entry = sizeof(uint32_t) + sizeof(uint16_t);
        const uint8_t *bytes = load_take(reader, entry * (size_t)file->line_entry_count);
        if (bytes == NULL)
        {
            return MRB_DUMP_GENERAL_FAILURE;
        }
        mrb_irep_debug_info_line *flat_map = (mrb_irep_debug_info_line *)mrb_calloc(
            mrb, file->line_entry_count, sizeof(mrb_irep_debug_info_line));
        for (size_t l = 0; l < file->line_entry_count; l++)
        {
            flat_map[l].start_pos = bin_to_uint32(bytes + l * entry);
            flat_map[l].line = bin_to_uint16(bytes + l * entry + sizeof(uint32_t));
        }
        file->lines.flat_map = flat_map;
        return MRB_DUMP_OK;
    }
    case mrb_debug_line_packed_map: {
        const uint8_t *bytes = load_take(reader, (size_t)file->line_entry_count);
        if (bytes == NULL)
        {
            return MRB_DUMP_GENERAL_FAILURE;
        }
        uint8_t *packed_map = (uint8_t *)mrb_malloc(mrb, (size_t)file->line_entry_count);
        memcpy(packed_map, bytes, file->line_entry_count);
        file->lines.packed_map = packed_map;
        return MRB_DUMP_OK;
    }
    }
    return MRB_DUMP_GENERAL_FAILURE;
}

static int read_debug_record(mrb_state *mrb, load_reader *reader, mrb_irep *irep,
                             const mrb_sym *filenames, size_t filenames_len)
{
    if (irep->debug_info)
    {
        return MRB_DUMP_INVALID_IREP;
    }
    mrb_irep_debug_info *debug =
        (mrb_irep_debug_info *)mrb_calloc(mrb, 1, sizeof(mrb_irep_debug_info));
    irep->debug_info = debug;
    debug->pc_count = irep->ilen;

    size_t record_start = reader->left;
    uint32_t record_size = 0;
    uint16_t flen = 0;
    if (!load_u32(reader, &record_size) || !load_u16(reader, &flen))
    {
        return MRB_DUMP_GENERAL_FAILURE;
    }
    debug->files =
        (mrb_irep_debug_info_file **)mrb_calloc(mrb, flen, sizeof(mrb_irep_debug_info_file *));
    for (uint16_t f_idx = 0; f_idx < flen; f_idx++)
    {
        mrb_irep_debug_info_file *file =
            (mrb_irep_debug_info_file *)mrb_calloc(mrb, 1, sizeof(*file));
        debug->files[f_idx] = file;
        debug->flen = (uint16_t)(f_idx + 1);
        uint16_t filename_idx = 0;
        uint8_t line_type = 0;
        if (!load_u32(reader, &file->start_pos) || !load_u16(reader, &filename_idx) ||
            !load_u32(reader, &file->line_entry_count) || !load_u8(reader, &line_type))
        {
            return MRB_DUMP_GENERAL_FAILURE;
        }
        if (filename_idx >= filenames_len)
        {
            return MRB_DUMP_GENERAL_FAILURE;
        }
        file->filename_sym = filenames[filename_idx];
        switch (line_type)
        {
        case mrb_debug_line_ary:
            file->line_type = mrb_debug_line_ary;
            break;
        case mrb_debug_line_flat_map:
            file->line_type = mrb_debug_line_flat_map;
            break;
        case mrb_debug_line_packed_map:
            file->line_type = mrb_debug_line_packed_map;
            break;
        default:
            return MRB_DUMP_GENERAL_FAILURE;
        }
        int result = read_debug_lines(mrb, reader, file);
        if (result != MRB_DUMP_OK)
        {
            return result;
        }
    }
    if (record_start - reader->left != record_size)
    {
        return MRB_DUMP_GENERAL_FAILURE;
    }
    for (uint16_t i = 0; i < irep->rlen; i++)
    {
        int ret = read_debug_record(mrb, reader, irep->reps[i], filenames, filenames_len);
        if (ret != MRB_DUMP_OK)
        {
            return ret;
        }
    }
    return MRB_DUMP_OK;
}

static int read_section_debug(mrb_state *mrb, load_reader section, mrb_irep *irep)
{
    if (load_take(&section, sizeof(struct rite_section_debug_header)) == NULL)
    {
        return MRB_DUMP_GENERAL_FAILURE;
    }
    uint16_t filenames_len = 0;
    if (!load_u16(&section, &filenames_len))
    {
        return MRB_DUMP_GENERAL_FAILURE;
    }
    int result = MRB_DUMP_OK;
    mrb_value filenames_obj = mrb_str_new(mrb, NULL, (mrb_int)(sizeof(mrb_sym) * filenames_len));
    mrb_sym *filenames = (mrb_sym *)RSTRING_PTR(filenames_obj);
    for (uint16_t i = 0; i < filenames_len; i++)
    {
        uint16_t f_len = 0;
        const uint8_t *name = NULL;
        if (!load_u16(&section, &f_len) || (name = load_take(&section, f_len)) == NULL)
        {
            result = MRB_DUMP_GENERAL_FAILURE;
            goto debug_exit;
        }
        filenames[i] = mrb_intern(mrb, (const char *)name, (size_t)f_len);
    }
    result = read_debug_record(mrb, &section, irep, filenames, filenames_len);
    if (result == MRB_DUMP_OK && section.left != 0)
    {
        /* The section's size says it holds more than its records. */
        result = MRB_DUMP_GENERAL_FAILURE;
    }
debug_exit:
    mrb_str_resize(mrb, filenames_obj, 0);
    return result;
}

static int read_lv_record(mrb_state *mrb, load_reader *reader, mrb_irep *irep, const mrb_sym *syms,
                          uint32_t syms_len)
{
    if (irep->nlocals == 0)
    {
        return MRB_DUMP_GENERAL_FAILURE;
    }
    if (irep->lv != NULL)
    {
        return MRB_DUMP_INVALID_IREP;
    }
    mrb_sym *lv = (mrb_sym *)mrb_calloc(mrb, (size_t)irep->nlocals - 1, sizeof(mrb_sym));
    irep->lv = lv;
    for (uint16_t i = 0; i + 1 < irep->nlocals; i++)
    {
        uint16_t sym_idx = 0;
        if (!load_u16(reader, &sym_idx))
        {
            return MRB_DUMP_GENERAL_FAILURE;
        }
        if (sym_idx == RITE_LV_NULL_MARK)
        {
            lv[i] = 0;
        }
        else if (sym_idx >= syms_len)
        {
            return MRB_DUMP_GENERAL_FAILURE;
        }
        else
        {
            lv[i] = syms[sym_idx];
        }
    }
    for (uint16_t i = 0; i < irep->rlen; i++)
    {
        int ret = read_lv_record(mrb, reader, irep->reps[i], syms, syms_len);
        if (ret != MRB_DUMP_OK)
        {
            return ret;
        }
    }
    return MRB_DUMP_OK;
}

static int read_section_lv(mrb_state *mrb, load_reader section, mrb_irep *irep)
{
    if (load_take(&section, sizeof(struct rite_section_lv_header)) == NULL)
    {
        return MRB_DUMP_READ_FAULT;
    }
    uint32_t syms_len = 0;
    if (!load_u32(&section, &syms_len))
    {
        return MRB_DUMP_READ_FAULT;
    }
    /* Each name takes two bytes at least, so a count the section cannot hold
     * is refused before anything is allocated for it. */
    if (syms_len > section.left / sizeof(uint16_t))
    {
        return MRB_DUMP_READ_FAULT;
    }
    int result = MRB_DUMP_OK;
    mrb_value syms_obj = mrb_str_new(mrb, NULL, (mrb_int)(sizeof(mrb_sym) * (size_t)syms_len));
    mrb_sym *syms = (mrb_sym *)RSTRING_PTR(syms_obj);
    for (uint32_t i = 0; i < syms_len; i++)
    {
        uint16_t str_len = 0;
        const uint8_t *name = NULL;
        if (!load_u16(&section, &str_len) || (name = load_take(&section, str_len)) == NULL)
        {
            result = MRB_DUMP_READ_FAULT;
            goto lv_exit;
        }
        syms[i] = mrb_intern(mrb, (const char *)name, str_len);
    }
    result = read_lv_record(mrb, &section, irep, syms, syms_len);
    if (result == MRB_DUMP_OK && section.left != 0)
    {
        result = MRB_DUMP_GENERAL_FAILURE;
    }
lv_exit:
    mrb_str_resize(mrb, syms_obj, 0);
    return result;
}

static int read_binary_header(const uint8_t *bin, size_t bufsize, size_t *bin_size)
{
    const struct rite_binary_header *header = (const struct rite_binary_header *)bin;

    if (bufsize < sizeof(struct rite_binary_header))
    {
        return MRB_DUMP_READ_FAULT;
    }
    if (memcmp(header->binary_ident, RITE_BINARY_IDENT, sizeof(header->binary_ident)) != 0)
    {
        return MRB_DUMP_INVALID_FILE_HEADER;
    }
    /* if major version is different, they are incompatible */
    if (memcmp(header->major_version, RITE_BINARY_MAJOR_VER, sizeof(header->major_version)) != 0)
    {
        return MRB_DUMP_INVALID_FILE_HEADER;
    }
    /* if minor version is different, we can accept the older version */
    if (memcmp(header->minor_version, RITE_BINARY_MINOR_VER, sizeof(header->minor_version)) > 0)
    {
        return MRB_DUMP_INVALID_FILE_HEADER;
    }
    *bin_size = (size_t)bin_to_uint32(header->binary_size);
    if (bufsize < *bin_size || *bin_size < sizeof(struct rite_binary_header))
    {
        return MRB_DUMP_READ_FAULT;
    }
    return MRB_DUMP_OK;
}

static mrb_bool section_is(const struct rite_section_header *header, const char *ident)
{
    return memcmp(header->section_ident, ident, sizeof(header->section_ident)) == 0;
}

static struct RProc *read_irep(mrb_state *mrb, const uint8_t *bin, size_t bufsize)
{
    struct RProc *proc = NULL;
    mrb_irep *irep = NULL;
    size_t bin_size = 0;

    if ((mrb == NULL) || (bin == NULL))
    {
        return NULL;
    }
    if (read_binary_header(bin, bufsize, &bin_size) != MRB_DUMP_OK)
    {
        return NULL;
    }
    load_reader sections = load_reader_of(bin + sizeof(struct rite_binary_header),
                                          bin_size - sizeof(struct rite_binary_header));
    while (sections.left > sizeof(struct rite_section_header))
    {
        const struct rite_section_header *section_header =
            (const struct rite_section_header *)sections.at;
        size_t section_size = (size_t)bin_to_uint32(section_header->section_size);
        /* A section holds at least its header, so every step moves on. */
        if (section_size < sizeof(struct rite_section_header))
        {
            return NULL;
        }
        const uint8_t *section_bytes = load_take(&sections, section_size);
        if (section_bytes == NULL)
        {
            return NULL;
        }
        load_reader section = load_reader_of(section_bytes, section_size);
        if (section_is(section_header, RITE_SECTION_IREP_IDENT))
        {
            if (irep != NULL)
            {
                return NULL; /* a second program */
            }
            irep = read_section_irep(mrb, section, &proc);
            if (!irep)
            {
                return NULL;
            }
        }
        else if (section_is(section_header, RITE_SECTION_DEBUG_IDENT))
        {
            if (!irep || read_section_debug(mrb, section, irep) < MRB_DUMP_OK)
            {
                return NULL;
            }
        }
        else if (section_is(section_header, RITE_SECTION_LV_IDENT))
        {
            if (!irep || read_section_lv(mrb, section, irep) < MRB_DUMP_OK)
            {
                return NULL;
            }
        }
        else if (!section_is(section_header, RITE_BINARY_EOF))
        {
            break;
        }
    }
    return proc;
}

static struct RProc *mrb_proc_read_irep(mrb_state *mrb, const uint8_t *bin)
{
    return read_irep(mrb, bin, (size_t)UINT32_MAX);
}

DEFINE_READ_IREP_FUNC(mrb_irep *mrb_read_irep(mrb_state *mrb, const uint8_t *bin),
                      mrb_proc_read_irep(mrb, bin))

static struct RProc *mrb_proc_read_irep_buf(mrb_state *mrb, const void *buf, size_t bufsize)
{
    return read_irep(mrb, (const uint8_t *)buf, bufsize);
}

DEFINE_READ_IREP_FUNC(MRB_API mrb_irep *mrb_read_irep_buf(mrb_state *mrb, const void *buf,
                                                          size_t bufsize),
                      mrb_proc_read_irep_buf(mrb, buf, bufsize))

static void irep_error(mrb_state *mrb)
{
    mrb_exc_set(mrb, mrb_exc_new_lit(mrb, E_SCRIPT_ERROR, "irep load error"));
}

static mrb_value load_irep(mrb_state *mrb, struct RProc *proc, mrb_ccontext *c)
{
    if (!proc || !proc->body.irep)
    {
        irep_error(mrb);
        return mrb_nil_value();
    }
    proc->c = NULL;
    if (c && c->no_exec)
    {
        return mrb_obj_value(proc);
    }
    return mrb_top_run(mrb, proc, mrb_top_self(mrb), 0);
}

MRB_API mrb_value mrb_load_irep_cxt(mrb_state *mrb, const uint8_t *bin, mrb_ccontext *c)
{
    struct RProc *proc = mrb_proc_read_irep(mrb, bin);
    if (!proc)
    {
        return mrb_undef_value();
    }
    return load_irep(mrb, proc, c);
}

MRB_API mrb_value mrb_load_irep_buf_cxt(mrb_state *mrb, const void *buf, size_t bufsize,
                                        mrb_ccontext *c)
{
    return load_irep(mrb, mrb_proc_read_irep_buf(mrb, buf, bufsize), c);
}

MRB_API mrb_value mrb_load_irep(mrb_state *mrb, const uint8_t *bin)
{
    return mrb_load_irep_cxt(mrb, bin, NULL);
}

MRB_API mrb_value mrb_load_irep_buf(mrb_state *mrb, const void *buf, size_t bufsize)
{
    return mrb_load_irep_buf_cxt(mrb, buf, bufsize, NULL);
}

MRB_API mrb_value mrb_load_proc(mrb_state *mrb, struct RProc *proc)
{
    return mrb_top_run(mrb, proc, mrb_top_self(mrb), 0);
}
