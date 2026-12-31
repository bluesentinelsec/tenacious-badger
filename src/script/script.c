/* Script states: mruby with the engine's VFS, allocator, log and errors
 * (badger/script.h, docs/scripting.md). */
#include "badger/script.h"

#include "script_internal.h"

#include "badger/allocator.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/compile.h>
#include <mruby/debug.h>
#include <mruby/dump.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/irep.h>
#include <mruby/presym.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Every block a custom allocator gives the state carries its size before it,
 * in a header aligned for any object: mruby frees and resizes blocks without
 * saying their size, which an allocator needs (badger/allocator.h). */
#define TB_SCRIPT_BLOCK_ALIGNMENT 16
#define TB_SCRIPT_BLOCK_HEADER 16
/* The suffix of a script's file. */
#define TB_SCRIPT_SUFFIX ".rb"

/* ---------------------------------------------------------------------------
 * Memory.
 * ------------------------------------------------------------------------- */

static void *tb_script_allocf(mrb_state *mrb, void *memory, size_t size, void *userdata)
{
    (void)mrb;
    const tb_allocator *allocator = (const tb_allocator *)userdata;
    unsigned char *block = memory == NULL ? NULL : (unsigned char *)memory - TB_SCRIPT_BLOCK_HEADER;
    size_t old_size = 0;
    if (block != NULL)
    {
        memcpy(&old_size, block, sizeof(old_size));
    }
    if (size == 0)
    {
        if (block != NULL)
        {
            tb_allocator_free(allocator, block, old_size + TB_SCRIPT_BLOCK_HEADER,
                              TB_SCRIPT_BLOCK_ALIGNMENT);
        }
        return NULL;
    }
    if (size > SIZE_MAX - TB_SCRIPT_BLOCK_HEADER)
    {
        return NULL;
    }
    unsigned char *resized = (unsigned char *)tb_allocator_try_realloc(
        allocator, block, old_size + TB_SCRIPT_BLOCK_HEADER, size + TB_SCRIPT_BLOCK_HEADER,
        TB_SCRIPT_BLOCK_ALIGNMENT);
    if (resized == NULL)
    {
        return NULL;
    }
    memcpy(resized, &size, sizeof(size));
    return resized + TB_SCRIPT_BLOCK_HEADER;
}

char *tb_script_copy(const char *text, size_t length)
{
    char *copy = (char *)tb_allocator_alloc(NULL, length + 1, 1);
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

void tb_script_release_text(char **text)
{
    if (*text != NULL)
    {
        tb_allocator_free(NULL, *text, tb_str_length(*text) + 1, 1);
        *text = NULL;
    }
}

void tb_script_names_push(tb_script_names *names, char *name)
{
    if (names->count == names->capacity)
    {
        size_t capacity = names->capacity == 0 ? 8 : names->capacity * 2;
        names->names =
            (char **)tb_allocator_realloc(NULL, names->names, names->capacity * sizeof(char *),
                                          capacity * sizeof(char *), TB_ALIGN_OF(char *));
        names->capacity = capacity;
    }
    names->names[names->count] = name;
    names->count += 1;
}

size_t tb_script_names_find(const tb_script_names *names, const char *name)
{
    for (size_t index = 0; index < names->count; index++)
    {
        if (tb_str_equal(names->names[index], name))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

void tb_script_names_release(tb_script_names *names)
{
    for (size_t index = 0; index < names->count; index++)
    {
        tb_script_release_text(&names->names[index]);
    }
    tb_allocator_free(NULL, names->names, names->capacity * sizeof(char *), TB_ALIGN_OF(char *));
    *names = TB_LITERAL(tb_script_names){0};
}

/* ---------------------------------------------------------------------------
 * Errors.
 * ------------------------------------------------------------------------- */

void tb_script_clear_error(tb_script *script)
{
    tb_script_release_text(&script->error_class);
    tb_script_release_text(&script->error_message);
    tb_script_release_text(&script->error_file);
    tb_script_release_text(&script->error_backtrace);
    script->error = TB_LITERAL(tb_script_error){TB_SCRIPT_OK, "", "", "", 0, "", 0};
}

tb_script_result tb_script_fail(tb_script *script, tb_script_result result, const char *class_name,
                                const char *message, const char *file, int32_t line,
                                const char *backtrace)
{
    tb_script_clear_error(script);
    script->error_class = tb_script_copy(class_name, tb_str_length(class_name));
    script->error_message = tb_script_copy(message, tb_str_length(message));
    script->error_file = tb_script_copy(file, tb_str_length(file));
    script->error_backtrace = tb_script_copy(backtrace, tb_str_length(backtrace));
    script->error = TB_LITERAL(tb_script_error){.result = result,
                                                .class_name = script->error_class,
                                                .message = script->error_message,
                                                .file = script->error_file,
                                                .line = line,
                                                .backtrace = script->error_backtrace,
                                                .exit_status = 0};
    return result;
}

/* The file and line of a backtrace's frame, "file:line" or "file:line:in method". */
static void tb_script_frame_position(const char *frame, size_t length, size_t *file_length,
                                     int32_t *line)
{
    *file_length = length;
    *line = 0;
    size_t end = tb_str_find(frame, 0, length, ":in ");
    if (end == TB_STR_NOT_FOUND)
    {
        end = length;
    }
    size_t colon = tb_str_rfind_char(frame, 0, end, ':');
    if (colon == TB_STR_NOT_FOUND)
    {
        return;
    }
    int32_t value = 0;
    for (size_t index = colon + 1; index < end; index++)
    {
        if (frame[index] < '0' || frame[index] > '9' || value > (INT32_MAX - 9) / 10)
        {
            return;
        }
        value = value * 10 + (frame[index] - '0');
    }
    *file_length = colon;
    *line = value;
}

typedef struct tb_script_exception_text
{
    mrb_value exception;
    mrb_value message;
    mrb_value backtrace;
} tb_script_exception_text;

static mrb_value tb_script_describe_exception(mrb_state *mrb, void *userdata)
{
    tb_script_exception_text *text = (tb_script_exception_text *)userdata;
    text->message =
        mrb_obj_as_string(mrb, mrb_funcall_id(mrb, text->exception, MRB_SYM(message), 0));
    text->backtrace = mrb_exc_backtrace(mrb, text->exception);
    return mrb_nil_value();
}

/* The status a SystemExit carries; 0 for any other exception. */
static int32_t tb_script_exit_status(mrb_state *mrb, mrb_value exception)
{
    if (!tb_str_equal(mrb_obj_classname(mrb, exception), "SystemExit"))
    {
        return 0;
    }
    mrb_value status = mrb_iv_get(mrb, exception, mrb_intern_lit(mrb, "@status"));
    if (!mrb_integer_p(status))
    {
        return 0;
    }
    mrb_int value = mrb_integer(status);
    if (value < INT32_MIN || value > INT32_MAX)
    {
        return 1;
    }
    return (int32_t)value;
}

/* Records the exception that a script raised and did not rescue, and clears it. */
tb_script_result tb_script_fail_raised(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_exception_text text = {mrb_obj_value(mrb->exc), mrb_nil_value(), mrb_nil_value()};
    mrb->exc = NULL;
    bool nomemory = mrb_obj_ptr(text.exception) == mrb->nomem_err;
    const char *class_name = mrb_obj_classname(mrb, text.exception);
    mrb_bool failed = FALSE;
    (void)mrb_protect_error(mrb, tb_script_describe_exception, &text, &failed);
    mrb->exc = NULL;
    const char *message = "";
    if (!failed && mrb_string_p(text.message))
    {
        message = mrb_string_cstr(mrb, text.message);
    }
    mrb_value lines = mrb_ary_new(mrb);
    if (!failed && mrb_array_p(text.backtrace))
    {
        lines = text.backtrace;
    }
    mrb_value joined = mrb_str_new(mrb, NULL, 0);
    for (mrb_int index = 0; index < RARRAY_LEN(lines); index++)
    {
        mrb_value frame = RARRAY_PTR(lines)[index];
        if (mrb_string_p(frame))
        {
            mrb_str_cat_str(mrb, joined, frame);
            mrb_str_cat_lit(mrb, joined, "\n");
        }
    }
    char *file = NULL;
    int32_t line = 0;
    if (RARRAY_LEN(lines) > 0 && mrb_string_p(RARRAY_PTR(lines)[0]))
    {
        mrb_value first = RARRAY_PTR(lines)[0];
        size_t file_length = 0;
        tb_script_frame_position(RSTRING_PTR(first), (size_t)RSTRING_LEN(first), &file_length,
                                 &line);
        file = tb_script_copy(RSTRING_PTR(first), file_length);
    }
    int32_t status = tb_script_exit_status(mrb, text.exception);
    tb_script_result result =
        tb_script_fail(script, nomemory ? TB_SCRIPT_NO_MEMORY : TB_SCRIPT_RAISED, class_name,
                       message, file == NULL ? "" : file, line, mrb_string_cstr(mrb, joined));
    script->error.exit_status = status;
    tb_script_release_text(&file);
    mrb_gc_arena_restore(mrb, arena);
    return result;
}

/* ---------------------------------------------------------------------------
 * Reading scripts.
 * ------------------------------------------------------------------------- */

/* Reads a file of the VFS in full; the caller releases it with tb_free().
 * Its size is the VFS's: a compressed entry of a package is a stream that
 * cannot tell its own. */
static tb_vfs_result tb_script_read(tb_script *script, const char *name, char **source,
                                    size_t *length)
{
    tb_stream stream = {0};
    tb_vfs_info info = TB_ZERO;
    tb_vfs_result result = tb_vfs_query(script->vfs, name, tb_str_length(name), &info);
    if (result == TB_VFS_OK && info.kind != TB_VFS_FILE)
    {
        result = TB_VFS_NOT_A_FILE;
    }
    if (result != TB_VFS_OK)
    {
        return result;
    }
    if (info.size > TB_SCRIPT_MOST_SOURCE)
    {
        return TB_VFS_INPUT_FAILED;
    }
    result = tb_vfs_open(script->vfs, name, tb_str_length(name), NULL, &stream);
    if (result != TB_VFS_OK)
    {
        return result;
    }
    *length = (size_t)info.size;
    *source = (char *)tb_malloc(*length + 1);
    if (tb_stream_read_exact(&stream, *source, *length) != TB_STREAM_OK)
    {
        tb_free(*source);
        *source = NULL;
        result = TB_VFS_INPUT_FAILED;
        goto cleanup;
    }
    (*source)[*length] = '\0';
cleanup:
    (void)tb_stream_close(&stream);
    return result;
}

/* Joins a directory and a relative name, resolving "." and "..", into a VFS
 * name; NULL when the name climbs out of the VFS. */
static char *tb_script_join(const char *directory, const char *name)
{
    char *joined = tb_fmt_string(NULL, "%s%s%s", directory, directory[0] == '\0' ? "" : "/", name);
    size_t length = tb_str_length(joined);
    char *normal = (char *)tb_malloc(length + 1);
    size_t written = 0;
    size_t start = 0;
    bool valid = true;
    while (start <= length)
    {
        size_t end = tb_str_find_char(joined, start, length, '/');
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        size_t part = end - start;
        if (part == 2 && joined[start] == '.' && joined[start + 1] == '.')
        {
            if (written == 0)
            {
                valid = false;
                break;
            }
            /* The string functions read a terminated string. */
            normal[written] = '\0';
            size_t slash = tb_str_rfind_char(normal, 0, written, '/');
            written = slash == TB_STR_NOT_FOUND ? 0 : slash;
        }
        else if (part > 0 && !(part == 1 && joined[start] == '.'))
        {
            if (written > 0)
            {
                normal[written++] = '/';
            }
            memcpy(normal + written, joined + start, part);
            written += part;
        }
        start = end + 1;
    }
    normal[written] = '\0';
    tb_free(joined);
    if (!valid || written == 0)
    {
        tb_free(normal);
        return NULL;
    }
    char *name_copy = tb_script_copy(normal, written);
    tb_free(normal);
    return name_copy;
}

/* The names Windows keeps for devices, which a file of any extension is on
 * Windows whatever its directory: "con.rb" is the console. */
static const char *const tb_script_devices[] = {
    "CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3",   "COM4",   "COM5",
    "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3",   "LPT4",   "LPT5",
    "LPT6", "LPT7", "LPT8", "LPT9", "COM0", "LPT0", "CLOCK$", "CONIN$", "CONOUT$",
};

static char tb_script_upper(char c)
{
    if (c >= 'a' && c <= 'z')
    {
        return (char)(c - 'a' + 'A');
    }
    return c;
}

/* Whether two names are the same but for the case of their ASCII letters. */
static bool tb_script_same_but_case(const char *left, const char *right)
{
    size_t index = 0;
    while (left[index] != '\0' && right[index] != '\0')
    {
        if (tb_script_upper(left[index]) != tb_script_upper(right[index]))
        {
            return false;
        }
        index++;
    }
    return left[index] == right[index];
}

/* Whether a component, of `length` bytes, is a device's name, with or
 * without an extension. */
static bool tb_script_is_device(const char *part, size_t length)
{
    size_t stem = 0;
    while (stem < length && part[stem] != '.')
    {
        stem++;
    }
    for (size_t index = 0; index < sizeof(tb_script_devices) / sizeof(tb_script_devices[0]);
         index++)
    {
        const char *device = tb_script_devices[index];
        size_t matched = 0;
        while (matched < stem && device[matched] != '\0' &&
               tb_script_upper(part[matched]) == device[matched])
        {
            matched++;
        }
        if (matched == stem && device[matched] == '\0')
        {
            return true;
        }
    }
    return false;
}

/* Why a script may not require a name, or NULL when it may. The VFS refuses
 * some of these too; a script is told each in its own words. */
const char *tb_script_name_fault(const char *name)
{
    const size_t length = tb_str_length(name);
    if (length == 0)
    {
        return "an empty name";
    }
    if (length > TB_SCRIPT_MOST_NAME)
    {
        return "a name longer than a script may name";
    }
    if (name[0] == '/')
    {
        return "an absolute name: a script names files from its root";
    }
    for (size_t index = 0; index < length; index++)
    {
        const unsigned char c = (unsigned char)name[index];
        if (c < 0x20 || c == 0x7f)
        {
            return "a control character";
        }
        if (c == '\\')
        {
            return "a backslash: a name is written with /";
        }
        if (c == ':')
        {
            return "a colon: no drive, device or stream";
        }
    }
    size_t start = 0;
    while (start <= length)
    {
        size_t end = tb_str_find_char(name, start, length, '/');
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        const char *part = name + start;
        const size_t part_length = end - start;
        const bool dots = (part_length == 1 && part[0] == '.') ||
                          (part_length == 2 && part[0] == '.' && part[1] == '.');
        if (part_length == 0)
        {
            return "an empty component";
        }
        if (!dots && (part[part_length - 1] == '.' || part[part_length - 1] == ' '))
        {
            return "a component that ends with a dot or a space, which Windows drops";
        }
        if (tb_script_is_device(part, part_length))
        {
            return "a name Windows keeps for a device";
        }
        if (dots && end == length)
        {
            return "a name of a directory, not of a script";
        }
        start = end + 1;
    }
    return NULL;
}

/* Whether a root is a name of the VFS, or "" for the whole of it. */
static bool tb_script_valid_root(const char *root)
{
    if (root[0] == '\0')
    {
        return true;
    }
    const size_t length = tb_str_length(root);
    if (root[length - 1] == '/' || tb_script_name_fault(root) != NULL)
    {
        return false;
    }
    char *normal = tb_script_join("", root);
    const bool same = normal != NULL && tb_str_equal(normal, root);
    tb_script_release_text(&normal);
    return same;
}

/* Whether a VFS name is under a root. */
static bool tb_script_under(const char *root, const char *name)
{
    const size_t length = tb_str_length(root);
    if (length == 0)
    {
        return true;
    }
    return tb_str_starts_with(name, root) && name[length] == '/';
}

/* The first root a VFS name is under, by its index; SIZE_MAX for none. */
static size_t tb_script_root_of(const tb_script *script, const char *name)
{
    for (size_t index = 0; index < script->root_count; index++)
    {
        if (tb_script_under(script->roots[index], name))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

/* A file the state has loaded, or is loading, whose name differs from this
 * one only by case; NULL for none. On a system that folds case they are one
 * file, which would run twice. */
static const char *tb_script_case_twin(const tb_script *script, const char *name)
{
    const tb_script_names *lists[2] = {&script->required, &script->requiring};
    for (size_t list = 0; list < 2; list++)
    {
        for (size_t index = 0; index < lists[list]->count; index++)
        {
            const char *other = lists[list]->names[index];
            if (!tb_str_equal(other, name) && tb_script_same_but_case(other, name))
            {
                return other;
            }
        }
    }
    return NULL;
}

/* The name of the bytecode of a script's file: "lib/app.rb" gives
 * "lib/app.mrb". The caller releases it. */
static char *tb_script_bytecode_name(const char *name)
{
    size_t stem = tb_str_length(name) - (sizeof(TB_SCRIPT_SUFFIX) - 1);
    char *base = tb_str_sub(NULL, name, 0, stem);
    char *bytecode = tb_str_cat(NULL, base, TB_SCRIPT_BYTECODE_SUFFIX);
    tb_str_free(NULL, base);
    return bytecode;
}

static bool tb_script_vfs_has_file(tb_script *script, const char *name)
{
    tb_vfs_info info = TB_ZERO;
    return tb_vfs_query(script->vfs, name, tb_str_length(name), &info) == TB_VFS_OK &&
           info.kind == TB_VFS_FILE;
}

/* Whether a script's file is there: its source, or, in a state that reads
 * bytecode, its bytecode. */
static bool tb_script_is_file(tb_script *script, const char *name)
{
    if (tb_script_vfs_has_file(script, name))
    {
        return true;
    }
    if (!script->bytecode || !tb_str_ends_with(name, TB_SCRIPT_SUFFIX))
    {
        return false;
    }
    char *bytecode = tb_script_bytecode_name(name);
    bool found = tb_script_vfs_has_file(script, bytecode);
    tb_str_free(NULL, bytecode);
    return found;
}

/* The VFS name of the script a name requires: from `directory`, a directory
 * under one of the roots, as require_relative asks; or from each root in
 * turn, as require does, when it is NULL. The name takes ".rb" if it has
 * none. NULL when it may not be required, or is in no root, with why
 * recorded. */
static char *tb_script_locate(tb_script *script, const char *directory, const char *requested,
                              tb_script_result *result)
{
    *result = TB_SCRIPT_OK;
    const char *fault = tb_script_name_fault(requested);
    if (fault != NULL)
    {
        char *message = tb_fmt_string(NULL, "cannot load such file -- %s (%s)", requested, fault);
        *result = tb_script_fail(script, TB_SCRIPT_INVALID, "LoadError", message, "", 0, "");
        tb_str_free(NULL, message);
        return NULL;
    }
    char *with_suffix = tb_str_ends_with(requested, TB_SCRIPT_SUFFIX)
                            ? tb_str_dup(NULL, requested)
                            : tb_str_cat(NULL, requested, TB_SCRIPT_SUFFIX);
    char *found = NULL;
    char *first = NULL;
    const char *refusal = NULL;
    const char *twin = NULL;
    const size_t from_root = directory == NULL ? SIZE_MAX : tb_script_root_of(script, directory);
    for (size_t index = 0; index < script->root_count && found == NULL && refusal == NULL; index++)
    {
        if (from_root != SIZE_MAX && index != from_root)
        {
            continue;
        }
        const char *base = from_root == SIZE_MAX ? script->roots[index] : directory;
        char *candidate = tb_script_join(base, with_suffix);
        if (candidate == NULL || !tb_script_under(script->roots[index], candidate))
        {
            refusal = "it climbs out of its script root";
            tb_script_release_text(&candidate);
            break;
        }
        twin = tb_script_case_twin(script, candidate);
        if (twin != NULL)
        {
            /* Checked before the VFS is asked: on a system that folds case
             * the twin would be found, and run again. */
            found = candidate;
            break;
        }
        if (tb_script_is_file(script, candidate))
        {
            found = candidate;
            break;
        }
        if (first == NULL)
        {
            /* What a name in no root is called in its error. */
            first = candidate;
        }
        else
        {
            tb_script_release_text(&candidate);
        }
    }
    tb_str_free(NULL, with_suffix);
    if (found == NULL && refusal == NULL && first != NULL)
    {
        /* In no root: the first is the name its error gives. */
        char *message = tb_fmt_string(
            NULL, "cannot load such file -- %s (not found: no script %s, and %s)", requested, first,
            script->libraries == NULL ? "the state was given no native libraries"
                                      : "no native library of the name is registered");
        *result = tb_script_fail(script, TB_SCRIPT_NOT_FOUND, "LoadError", message, first, 0, "");
        tb_str_free(NULL, message);
        tb_script_release_text(&first);
        return NULL;
    }
    tb_script_release_text(&first);
    if (refusal != NULL)
    {
        char *message = tb_fmt_string(NULL, "cannot load such file -- %s (%s)", requested, refusal);
        *result = tb_script_fail(script, TB_SCRIPT_INVALID, "LoadError", message, "", 0, "");
        tb_str_free(NULL, message);
        return NULL;
    }
    if (twin != NULL)
    {
        char *message = tb_fmt_string(NULL,
                                      "cannot load such file -- %s (it differs only by case "
                                      "from %s, which is loaded)",
                                      found, twin);
        *result = tb_script_fail(script, TB_SCRIPT_INVALID, "LoadError", message, found, 0, "");
        tb_str_free(NULL, message);
        tb_script_release_text(&found);
        return NULL;
    }
    return found;
}

/* ---------------------------------------------------------------------------
 * Compiling and running.
 * ------------------------------------------------------------------------- */

/* What one compile-and-run needs, kept outside the frame that mruby may
 * longjmp out of. */
typedef struct tb_script_job
{
    const char *name;
    const char *source;
    size_t length;
    mrb_ccontext *context;
    struct mrb_parser_state *parser;
    /* Set when the source does not compile: where, and why. */
    bool syntax_error;
    int32_t line;
    char *message;
} tb_script_job;

/* Compiles the job's source and runs it. mruby may raise from anywhere in
 * here, out of memory included, and a nested run passes what its script
 * raises on to the caller's: the caller protects it. */
static mrb_value tb_script_run_job(mrb_state *mrb, void *userdata)
{
    tb_script_job *job = (tb_script_job *)userdata;
    job->context = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, job->context, job->name);
    job->context->capture_errors = TRUE;
    job->parser = mrb_parse_nstring(mrb, job->source, job->length, job->context);
    if (job->parser == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    if (job->parser->nerr > 0)
    {
        const struct mrb_parser_message *first = &job->parser->error_buffer[0];
        job->syntax_error = true;
        job->line = first->lineno;
        job->message = tb_str_dup(NULL, first->message == NULL ? "" : first->message);
        return mrb_nil_value();
    }
    struct mrb_parser_state *parser = job->parser;
    /* mrb_load_exec() releases the parser. */
    job->parser = NULL;
    (void)mrb_load_exec(mrb, parser, job->context);
    if (mrb->exc != NULL)
    {
        mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
    }
    return mrb_nil_value();
}

/* Compiles and runs source named `name`. Returns OK, or records why not. A
 * run from a script's require leaves what the script raised in mrb->exc,
 * for the require to raise again in the script that required it, backtrace
 * and all. */
tb_script_result tb_script_run(tb_script *script, const char *name, const char *source,
                               size_t length, bool from_ruby)
{
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_result result = TB_SCRIPT_OK;
    tb_script_job job = {name, source, length, NULL, NULL, false, 0, NULL};
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_run_job, &job, &raised);
    if (job.parser != NULL)
    {
        mrb_parser_free(job.parser);
    }
    if (job.context != NULL)
    {
        mrb_ccontext_free(mrb, job.context);
    }
    if (job.syntax_error)
    {
        result = tb_script_fail(script, TB_SCRIPT_SYNTAX_ERROR, "SyntaxError", job.message, name,
                                job.line, "");
    }
    else if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        result = from_ruby ? TB_SCRIPT_RAISED : tb_script_fail_raised(script);
    }
    tb_str_free(NULL, job.message);
    mrb_gc_arena_restore(mrb, arena);
    return result;
}

/* What one load of bytecode needs, kept outside the frame that mruby may
 * longjmp out of. */
typedef struct tb_script_bytecode_job
{
    const char *name;
    const uint8_t *bytes;
    size_t size;
    mrb_ccontext *context;
} tb_script_bytecode_job;

/* Loads the job's bytecode and runs it; protected by the caller, as
 * tb_script_run_job() is. */
static mrb_value tb_script_run_bytecode_job(mrb_state *mrb, void *userdata)
{
    tb_script_bytecode_job *job = (tb_script_bytecode_job *)userdata;
    job->context = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, job->context, job->name);
    job->context->no_exec = TRUE;
    /* The loader copies what it keeps, so the bytes may go after the call. */
    mrb_value loaded = mrb_load_irep_buf_cxt(mrb, job->bytes, job->size, job->context);
    if (mrb->exc != NULL)
    {
        mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
    }
    /* Run at the top level, as mrb_load_exec() runs source: definitions go
     * to Object, whatever method, such as require, runs the file. */
    struct RProc *proc = mrb_proc_ptr(loaded);
    MRB_PROC_SET_TARGET_CLASS(proc, mrb->object_class);
    if (mrb->c->ci != NULL)
    {
        mrb_vm_ci_target_class_set(mrb->c->ci, mrb->object_class);
    }
    (void)mrb_top_run(mrb, proc, mrb_top_self(mrb), 0);
    if (mrb->exc != NULL)
    {
        mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
    }
    return mrb_nil_value();
}

tb_script_result tb_script_run_bytecode(tb_script *script, const char *name, const uint8_t *bytes,
                                        size_t size, bool from_ruby)
{
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_result result = TB_SCRIPT_OK;
    tb_script_bytecode_job job = {name, bytes, size, NULL};
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_run_bytecode_job, &job, &raised);
    if (job.context != NULL)
    {
        mrb_ccontext_free(mrb, job.context);
    }
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        result = from_ruby ? TB_SCRIPT_RAISED : tb_script_fail_raised(script);
    }
    mrb_gc_arena_restore(mrb, arena);
    return result;
}

/* What one compile to bytecode needs, kept outside the frame that mruby may
 * longjmp out of. */
typedef struct tb_script_compile_job
{
    const char *name;
    const char *source;
    size_t length;
    mrb_ccontext *context;
    struct mrb_parser_state *parser;
    tb_script_syntax *syntax;
    bool syntax_error;
    uint8_t *dumped;
    size_t dumped_size;
} tb_script_compile_job;

/* Sets a syntax error, its message cut short at its capacity. */
static void tb_script_syntax_set(tb_script_syntax *syntax, int32_t line, int32_t column,
                                 const char *message)
{
    syntax->line = line;
    syntax->column = column;
    size_t length = tb_str_length(message);
    if (length >= sizeof(syntax->message))
    {
        length = sizeof(syntax->message) - 1;
    }
    memcpy(syntax->message, message, length);
    syntax->message[length] = '\0';
}

/* Parses the job's source and writes its bytecode, without running it. */
static mrb_value tb_script_compile_job_run(mrb_state *mrb, void *userdata)
{
    tb_script_compile_job *job = (tb_script_compile_job *)userdata;
    job->context = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, job->context, job->name);
    job->context->capture_errors = TRUE;
    job->context->no_exec = TRUE;
    job->parser = mrb_parse_nstring(mrb, job->source, job->length, job->context);
    if (job->parser == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    if (job->parser->nerr > 0)
    {
        job->syntax_error = true;
        const struct mrb_parser_message *first = &job->parser->error_buffer[0];
        tb_script_syntax_set(job->syntax, first->lineno, first->column,
                             first->message == NULL ? "" : first->message);
        return mrb_nil_value();
    }
    struct RProc *proc = mrb_generate_code(mrb, job->parser);
    if (proc == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    if (mrb_dump_irep(mrb, proc->body.irep, MRB_DUMP_DEBUG_INFO, &job->dumped, &job->dumped_size) !=
        MRB_DUMP_OK)
    {
        mrb_raise_nomemory(mrb);
    }
    return mrb_nil_value();
}

tb_script_result tb_script_compile(const char *name, const char *source, size_t length,
                                   uint8_t **bytecode, size_t *size, tb_script_syntax *syntax)
{
    TB_ASSERT(name != NULL && bytecode != NULL && size != NULL);
    TB_ASSERT(source != NULL || length == 0);
    *bytecode = NULL;
    *size = 0;
    tb_script_syntax unused = {0};
    tb_script_syntax *reported = syntax == NULL ? &unused : syntax;
    *reported = TB_LITERAL(tb_script_syntax){0};
    if (length > TB_SCRIPT_MOST_SOURCE)
    {
        return TB_SCRIPT_LIMIT;
    }
    /* A state of its own, with only Ruby's core: compiling needs no gem. */
    mrb_state *mrb = mrb_open_core(NULL, NULL);
    if (mrb == NULL)
    {
        return TB_SCRIPT_NO_MEMORY;
    }
    tb_script_result result = TB_SCRIPT_OK;
    tb_script_compile_job job = {
        name, length == 0 ? "" : source, length, NULL, NULL, reported, false, NULL, 0};
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_compile_job_run, &job, &raised);
    if (job.parser != NULL)
    {
        mrb_parser_free(job.parser);
    }
    if (job.context != NULL)
    {
        mrb_ccontext_free(mrb, job.context);
    }
    if (job.syntax_error)
    {
        result = TB_SCRIPT_SYNTAX_ERROR;
    }
    else if (raised && mrb_obj_ptr(exception) != mrb->nomem_err)
    {
        /* The code generator refused what the parser took, such as a method
         * of more registers than the VM has: the source is at fault. */
        char *message = tb_fmt_string(NULL, "the code generator refused it (%s)",
                                      mrb_obj_classname(mrb, exception));
        tb_script_syntax_set(reported, 0, 0, message);
        tb_str_free(NULL, message);
        result = TB_SCRIPT_SYNTAX_ERROR;
    }
    else if (raised || job.dumped == NULL)
    {
        result = TB_SCRIPT_NO_MEMORY;
    }
    else
    {
        *bytecode = (uint8_t *)tb_malloc(job.dumped_size == 0 ? 1 : job.dumped_size);
        memcpy(*bytecode, job.dumped, job.dumped_size);
        *size = job.dumped_size;
    }
    if (job.dumped != NULL)
    {
        mrb_free(mrb, job.dumped);
    }
    mrb_close(mrb);
    return result;
}

/* Requires a resolved VFS name: true when it ran, false when it had run. On
 * failure, records the error and returns the result through `outcome`. */
static bool tb_script_require_name(tb_script *script, char *name, bool from_ruby,
                                   tb_script_result *outcome)
{
    *outcome = TB_SCRIPT_OK;
    if (tb_script_names_find(&script->required, name) != SIZE_MAX)
    {
        tb_script_release_text(&name);
        return false;
    }
    if (tb_script_names_find(&script->requiring, name) != SIZE_MAX)
    {
        char *cycle = tb_str_dup(NULL, "");
        size_t from = tb_script_names_find(&script->requiring, name);
        for (size_t index = from; index < script->requiring.count; index++)
        {
            char *longer = tb_fmt_string(NULL, "%s%s -> ", cycle, script->requiring.names[index]);
            tb_str_free(NULL, cycle);
            cycle = longer;
        }
        char *message = tb_fmt_string(NULL, "require cycle: %s%s", cycle, name);
        *outcome = tb_script_fail(script, TB_SCRIPT_RAISED, "LoadError", message, name, 0, "");
        tb_str_free(NULL, message);
        tb_str_free(NULL, cycle);
        tb_script_release_text(&name);
        return false;
    }
    const char *limit = NULL;
    tb_vfs_info info = TB_ZERO;
    if (script->requiring.count >= TB_SCRIPT_MOST_DEPTH)
    {
        limit = "requires nested deeper than a state allows";
    }
    else if (script->required.count >= TB_SCRIPT_MOST_FILES)
    {
        limit = "more files than a state loads";
    }
    else if (tb_vfs_query(script->vfs, name, tb_str_length(name), &info) == TB_VFS_OK &&
             info.size > TB_SCRIPT_MOST_SOURCE)
    {
        limit = "a script larger than a state reads";
    }
    if (limit != NULL)
    {
        char *message = tb_fmt_string(NULL, "cannot load such file -- %s (%s)", name, limit);
        *outcome = tb_script_fail(script, TB_SCRIPT_LIMIT, "LoadError", message, name, 0, "");
        tb_str_free(NULL, message);
        tb_script_release_text(&name);
        return false;
    }
    char *source = NULL;
    size_t length = 0;
    bool bytecode = false;
    tb_vfs_result read = tb_script_read(script, name, &source, &length);
    if (read == TB_VFS_NOT_FOUND && script->bytecode && tb_str_ends_with(name, TB_SCRIPT_SUFFIX))
    {
        char *compiled = tb_script_bytecode_name(name);
        read = tb_script_read(script, compiled, &source, &length);
        tb_str_free(NULL, compiled);
        bytecode = read == TB_VFS_OK;
    }
    if (read != TB_VFS_OK)
    {
        char *message =
            tb_fmt_string(NULL, "cannot load such file -- %s (%s)", name, tb_vfs_result_name(read));
        tb_script_result result = TB_SCRIPT_INPUT_FAILED;
        if (read == TB_VFS_NOT_FOUND || read == TB_VFS_NOT_A_FILE)
        {
            result = TB_SCRIPT_NOT_FOUND;
        }
        else if (read == TB_VFS_INVALID)
        {
            result = TB_SCRIPT_INVALID;
        }
        *outcome = tb_script_fail(script, result, "LoadError", message, name, 0, "");
        tb_str_free(NULL, message);
        tb_script_release_text(&name);
        return false;
    }
    tb_script_names_push(&script->requiring, name);
    if (bytecode)
    {
        *outcome = tb_script_run_bytecode(script, name, (const uint8_t *)source, length, from_ruby);
    }
    else
    {
        *outcome = tb_script_run(script, name, source, length, from_ruby);
    }
    tb_free(source);
    script->requiring.count -= 1;
    if (*outcome != TB_SCRIPT_OK)
    {
        tb_script_release_text(&name);
        return false;
    }
    tb_script_names_push(&script->required, name);
    return true;
}

/* Raises in the running script the error that a nested require recorded. */
static mrb_noreturn void tb_script_raise_recorded(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    const tb_script_error *error = &script->error;
    struct RClass *class_ = mrb_exc_get_id(mrb, mrb_intern_cstr(mrb, error->class_name));
    if (error->result == TB_SCRIPT_SYNTAX_ERROR)
    {
        mrb_raisef(mrb, class_, "%s:%d: %s", error->file, (int)error->line, error->message);
    }
    mrb_raise(mrb, class_, error->message);
}

/* The directory of the file the calling Ruby code is in: for require_relative. */
static const char *tb_script_caller_file(mrb_state *mrb)
{
    const mrb_callinfo *ci = mrb->c->ci;
    if (ci <= mrb->c->cibase)
    {
        return NULL;
    }
    const mrb_callinfo *caller = ci - 1;
    if (caller->proc == NULL || MRB_PROC_CFUNC_P(caller->proc) || caller->pc == NULL)
    {
        return NULL;
    }
    mrb_irep *irep = caller->proc->body.irep;
    uint32_t pc = (uint32_t)(caller->pc - irep->iseq);
    return mrb_debug_get_filename(mrb, irep, pc > 0 ? pc - 1 : 0);
}

/* Requires a name, from a directory under a root or from the roots (NULL);
 * raises what the require raised, or what it recorded. */
static mrb_value tb_script_require_from(mrb_state *mrb, const char *directory)
{
    tb_script *script = (tb_script *)mrb->ud;
    const char *requested = NULL;
    mrb_get_args(mrb, "z", &requested);
    tb_script_result outcome = TB_SCRIPT_OK;
    bool native_ran = false;
    /* A native library is named from the roots, never beside a file. */
    if (directory == NULL && tb_script_native_require(script, requested, &native_ran, &outcome))
    {
        if (outcome != TB_SCRIPT_OK)
        {
            tb_script_raise_recorded(script);
        }
        return mrb_bool_value(native_ran);
    }
    char *name = tb_script_locate(script, directory, requested, &outcome);
    if (name == NULL)
    {
        tb_script_raise_recorded(script);
    }
    bool ran = tb_script_require_name(script, name, true, &outcome);
    if (outcome != TB_SCRIPT_OK && mrb->exc != NULL)
    {
        mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
    }
    if (outcome != TB_SCRIPT_OK)
    {
        tb_script_raise_recorded(script);
    }
    return mrb_bool_value(ran);
}

/* Kernel#require(name): a script of the roots, once. */
static mrb_value tb_script_m_require(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return tb_script_require_from(mrb, NULL);
}

/* Kernel#require_relative(name): a script beside the file that calls it, once;
 * from the roots when the caller is no file of a root, as a console line is not. */
static mrb_value tb_script_m_require_relative(mrb_state *mrb, mrb_value self)
{
    (void)self;
    tb_script *script = (tb_script *)mrb->ud;
    const char *caller = tb_script_caller_file(mrb);
    if (caller == NULL || tb_script_root_of(script, caller) == SIZE_MAX)
    {
        return tb_script_require_from(mrb, NULL);
    }
    size_t slash = tb_str_rfind_char(caller, 0, TB_STR_END, '/');
    char *directory =
        slash == TB_STR_NOT_FOUND ? tb_str_dup(NULL, "") : tb_str_sub(NULL, caller, 0, slash);
    /* The directory is copied into the state, so that a raise in the require
     * leaks nothing. */
    mrb_value kept = mrb_str_new_cstr(mrb, directory);
    tb_str_free(NULL, directory);
    return tb_script_require_from(mrb, RSTRING_CSTR(mrb, kept));
}

/* ---------------------------------------------------------------------------
 * Logging.
 * ------------------------------------------------------------------------- */

static void tb_script_log(tb_script *script, tb_log_level level, mrb_value text)
{
    if (script->log == NULL)
    {
        return;
    }
    (void)tb_log_write(script->log, level, NULL, 0, RSTRING_PTR(text), (size_t)RSTRING_LEN(text),
                       NULL, 0);
}

/* Joins the arguments' strings, as print does. */
static mrb_value tb_script_join_arguments(mrb_state *mrb, bool inspect, const char *separator)
{
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    mrb_value text = mrb_str_new(mrb, NULL, 0);
    for (mrb_int index = 0; index < count; index++)
    {
        if (index > 0)
        {
            mrb_str_cat_cstr(mrb, text, separator);
        }
        mrb_value part =
            inspect ? mrb_inspect(mrb, values[index]) : mrb_obj_as_string(mrb, values[index]);
        mrb_str_cat_str(mrb, text, part);
    }
    return text;
}

/* Kernel#print(*objects): one record of their strings, joined. */
static mrb_value tb_script_m_print(mrb_state *mrb, mrb_value self)
{
    (void)self;
    tb_script_log((tb_script *)mrb->ud, TB_LOG_INFO, tb_script_join_arguments(mrb, false, ""));
    return mrb_nil_value();
}

/* Kernel#puts(*objects): one record of their strings, a line each. */
static mrb_value tb_script_m_puts(mrb_state *mrb, mrb_value self)
{
    (void)self;
    tb_script_log((tb_script *)mrb->ud, TB_LOG_INFO, tb_script_join_arguments(mrb, false, "\n"));
    return mrb_nil_value();
}

/* Kernel#p(*objects): one record of their inspections; returns what Ruby's does. */
static mrb_value tb_script_m_p(mrb_state *mrb, mrb_value self)
{
    (void)self;
    tb_script_log((tb_script *)mrb->ud, TB_LOG_INFO, tb_script_join_arguments(mrb, true, "\n"));
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    if (count == 0)
    {
        return mrb_nil_value();
    }
    if (count == 1)
    {
        return values[0];
    }
    return mrb_ary_new_from_values(mrb, count, values);
}

/* Defines what the engine adds to Ruby; it raises when memory runs out. */
static mrb_value tb_script_define(mrb_state *mrb, void *userdata)
{
    (void)userdata;
    struct RClass *kernel = mrb->kernel_module;
    mrb_define_method(mrb, kernel, "require", tb_script_m_require, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, kernel, "require_relative", tb_script_m_require_relative,
                      MRB_ARGS_REQ(1));
    mrb_define_method(mrb, kernel, "print", tb_script_m_print, MRB_ARGS_ANY());
    mrb_define_method(mrb, kernel, "puts", tb_script_m_puts, MRB_ARGS_ANY());
    mrb_define_method(mrb, kernel, "p", tb_script_m_p, MRB_ARGS_ANY());
    /* Ruby's error for a file that cannot be required, which mruby's core
     * leaves to the gem that requires. */
    mrb_define_class(mrb, "LoadError", mrb_class_get(mrb, "ScriptError"));
    struct RClass *badger = mrb_define_module(mrb, "Badger");
    /* What the engine raises for a failure of its own, as AGENTS.md has it. */
    mrb_define_class_under(mrb, badger, "Error", E_STANDARD_ERROR);
    return mrb_nil_value();
}

/* ---------------------------------------------------------------------------
 * The public interface.
 * ------------------------------------------------------------------------- */

tb_script_result tb_script_create(const tb_script_config *config, tb_script **script)
{
    TB_ASSERT(config != NULL && script != NULL);
    *script = NULL;
    if (config->vfs == NULL)
    {
        return TB_SCRIPT_INVALID;
    }
    tb_allocator allocator = tb_allocator_resolve(config->allocator);
    /* The state's own records are the engine's, on its heap; the Ruby heap
     * comes from the allocator. */
    tb_script *made = TB_NEW(tb_script);
    made->allocator = allocator;
    made->custom_allocator = config->allocator != NULL;
    made->vfs = config->vfs;
    made->bytecode = config->bytecode;
    made->log = config->log;
    made->registry = config->registry;
    made->libraries = config->libraries;
    made->console = config->console == NULL ? tb_script_standard_console() : config->console;
    tb_script_clear_error(made);
    tb_script_result granted =
        tb_script_features_check(config->features, config->feature_count, NULL);
    if (granted == TB_SCRIPT_OK && config->arguments == NULL && config->argument_count > 0)
    {
        granted = TB_SCRIPT_INVALID;
    }
    if (granted != TB_SCRIPT_OK)
    {
        tb_script_destroy(made);
        return granted;
    }
    for (size_t index = 0; index < config->feature_count; index++)
    {
        for (size_t known = 0; known < tb_script_feature_count(); known++)
        {
            if (tb_str_equal(tb_script_feature_at(known)->name, config->features[index]))
            {
                made->granted[known] = true;
            }
        }
    }
    made->argument_count = config->argument_count;
    made->arguments = (char **)tb_calloc(config->argument_count == 0 ? 1 : config->argument_count,
                                         sizeof(char *));
    for (size_t index = 0; index < config->argument_count; index++)
    {
        const char *argument = config->arguments[index] == NULL ? "" : config->arguments[index];
        made->arguments[index] = tb_script_copy(argument, tb_str_length(argument));
    }
    if (config->root_count > TB_SCRIPT_MOST_ROOTS ||
        (config->roots == NULL && config->root_count > 0))
    {
        tb_script_destroy(made);
        return TB_SCRIPT_INVALID;
    }
    made->root_count = config->root_count == 0 ? 1 : config->root_count;
    made->roots = (char **)tb_calloc(made->root_count, sizeof(char *));
    for (size_t index = 0; index < made->root_count; index++)
    {
        const char *root = config->root_count == 0 ? "" : config->roots[index];
        if (root == NULL || !tb_script_valid_root(root))
        {
            tb_script_destroy(made);
            return TB_SCRIPT_INVALID;
        }
        made->roots[index] = tb_script_copy(root, tb_str_length(root));
    }
    made->mrb =
        made->custom_allocator ? mrb_open_allocf(tb_script_allocf, &made->allocator) : mrb_open();
    if (made->mrb == NULL)
    {
        tb_script_destroy(made);
        return TB_SCRIPT_NO_MEMORY;
    }
    made->mrb->ud = made;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(made->mrb, tb_script_define, NULL, &raised);
    if (raised)
    {
        made->mrb->exc = mrb_obj_ptr(exception);
        tb_script_result failed = tb_script_fail_raised(made);
        tb_script_destroy(made);
        return failed;
    }
    tb_script_result defined = tb_script_actor_define(made);
    if (defined == TB_SCRIPT_OK)
    {
        defined = tb_script_log_define(made);
    }
    if (defined == TB_SCRIPT_OK)
    {
        defined = tb_script_data_define(made);
    }
    if (defined == TB_SCRIPT_OK)
    {
        defined = tb_script_cli_define(made);
    }
    if (defined == TB_SCRIPT_OK)
    {
        defined = tb_script_math_define(made);
    }
    if (defined == TB_SCRIPT_OK)
    {
        defined = tb_script_features_define(made);
    }
    if (defined == TB_SCRIPT_OK && config->test)
    {
        defined = tb_script_test_define(made);
    }
    if (defined != TB_SCRIPT_OK)
    {
        tb_script_destroy(made);
        return defined;
    }
    *script = made;
    return TB_SCRIPT_OK;
}

void tb_script_destroy(tb_script *script)
{
    if (script == NULL)
    {
        return;
    }
    /* A session's compile context is the VM's: it goes first. */
    TB_ASSERT(script->session == NULL);
    if (script->mrb != NULL)
    {
        tb_script_debugger_detach(script->debugger);
        tb_script_actor_release(script);
        mrb_close(script->mrb);
    }
    tb_script_native_release(script);
    tb_script_clear_error(script);
    tb_script_test_release(script);
    tb_script_names_release(&script->required);
    tb_script_names_release(&script->requiring);
    for (size_t index = 0; script->roots != NULL && index < script->root_count; index++)
    {
        tb_script_release_text(&script->roots[index]);
    }
    tb_free(script->roots);
    for (size_t index = 0; script->arguments != NULL && index < script->argument_count; index++)
    {
        tb_script_release_text(&script->arguments[index]);
    }
    tb_free(script->arguments);
    tb_free(script->input);
    tb_free(script);
}

tb_script_result tb_script_require(tb_script *script, const char *name)
{
    TB_ASSERT(script != NULL && name != NULL);
    tb_script_clear_error(script);
    tb_script_result outcome = TB_SCRIPT_OK;
    bool native_ran = false;
    if (tb_script_native_require(script, name, &native_ran, &outcome))
    {
        return outcome;
    }
    char *resolved = tb_script_locate(script, NULL, name, &outcome);
    if (resolved == NULL)
    {
        return outcome;
    }
    (void)tb_script_require_name(script, resolved, false, &outcome);
    return outcome;
}

void tb_script_interrupt(tb_script *script)
{
    TB_ASSERT(script != NULL && script->mrb != NULL);
    mrb_interrupt(script->mrb);
}

void tb_script_interrupt_clear(tb_script *script)
{
    TB_ASSERT(script != NULL && script->mrb != NULL);
    mrb_interrupt_clear(script->mrb);
}

tb_script_result tb_script_eval(tb_script *script, const char *name, const char *source,
                                size_t length)
{
    TB_ASSERT(script != NULL && name != NULL && (source != NULL || length == 0));
    tb_script_clear_error(script);
    return tb_script_run(script, name, source == NULL ? "" : source, length, false);
}

bool tb_script_defines(const tb_script *script, const char *method)
{
    TB_ASSERT(script != NULL && method != NULL);
    mrb_state *mrb = script->mrb;
    mrb_sym name = mrb_intern_check_cstr(mrb, method);
    if (name == 0)
    {
        return false;
    }
    /* A method a script defines at the top level is Object's own, and
     * written in Ruby: Kernel's, and Object's of C, are Ruby's. */
    struct RClass *owner = mrb->object_class;
    const mrb_method_t found = mrb_method_search_vm(mrb, &owner, name);
    return !MRB_METHOD_UNDEF_P(found) && owner == mrb->object_class && !MRB_METHOD_CFUNC_P(found);
}

/* A call with an Array of strings, kept outside the frame mruby may longjmp out of. */
typedef struct tb_script_strings_call
{
    const char *method;
    const char *const *strings;
    size_t count;
} tb_script_strings_call;

static mrb_value tb_script_call_body(mrb_state *mrb, void *userdata)
{
    const tb_script_strings_call *call = (const tb_script_strings_call *)userdata;
    mrb_value strings = mrb_ary_new_capa(mrb, (mrb_int)call->count);
    for (size_t index = 0; index < call->count; index++)
    {
        mrb_ary_push(mrb, strings, mrb_str_new_cstr(mrb, call->strings[index]));
    }
    return mrb_funcall_argv(mrb, mrb_top_self(mrb), mrb_intern_cstr(mrb, call->method), 1,
                            &strings);
}

tb_script_result tb_script_call_with_strings(tb_script *script, const char *method,
                                             const char *const *strings, size_t count)
{
    TB_ASSERT(script != NULL && method != NULL && (strings != NULL || count == 0));
    tb_script_clear_error(script);
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_strings_call call = {method, strings, count};
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_call_body, &call, &raised);
    tb_script_result result = TB_SCRIPT_OK;
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        result = tb_script_fail_raised(script);
    }
    mrb_gc_arena_restore(mrb, arena);
    return result;
}

const tb_script_error *tb_script_last_error(const tb_script *script)
{
    TB_ASSERT(script != NULL);
    return &script->error;
}

const char *tb_script_result_name(tb_script_result result)
{
    switch (result)
    {
    case TB_SCRIPT_OK:
        return "ok";
    case TB_SCRIPT_INVALID:
        return "invalid";
    case TB_SCRIPT_NOT_FOUND:
        return "not found";
    case TB_SCRIPT_INPUT_FAILED:
        return "input failed";
    case TB_SCRIPT_SYNTAX_ERROR:
        return "syntax error";
    case TB_SCRIPT_RAISED:
        return "raised";
    case TB_SCRIPT_NO_MEMORY:
        return "no memory";
    case TB_SCRIPT_LIMIT:
        return "limit";
    case TB_SCRIPT_UNAVAILABLE:
        return "unavailable";
    case TB_SCRIPT_DUPLICATE:
        return "duplicate";
    case TB_SCRIPT_IN_USE:
        return "in use";
    }
    return "unknown result";
}
