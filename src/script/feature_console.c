/* The console feature (decision 0009): ARGV; STDIN, STDOUT and STDERR, of
 * class IO, with $stdin, $stdout and $stderr; Kernel's puts, print, p, gets,
 * warn, abort and exit on them; and SystemExit. Named as Ruby's standard
 * library names them, and written in C over the state's tb_script_console:
 * the process's standard streams, or a caller's. */
#include "script_feature.h"
#include "script_internal.h"

#include "badger/memory.h"

#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/error.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* What one read of input asks for, at most. */
#define TB_SCRIPT_CONSOLE_CHUNK 4096

/* How deep puts goes into arrays within arrays before it writes "[...]". */
#define TB_SCRIPT_CONSOLE_DEPTH 64

/* The file numbers of the three streams, as Ruby gives them. */
#define TB_SCRIPT_STDIN 0
#define TB_SCRIPT_STDOUT 1
#define TB_SCRIPT_STDERR 2

static struct RClass *tb_script_console_io_error(mrb_state *mrb)
{
    return mrb_class_get(mrb, "IOError");
}

/* ---------------------------------------------------------------------------
 * The streams.
 * ------------------------------------------------------------------------- */

static mrb_int tb_script_console_fileno(mrb_state *mrb, mrb_value io)
{
    mrb_value fileno = mrb_iv_get(mrb, io, mrb_intern_lit(mrb, "@fileno"));
    return mrb_integer_p(fileno) ? mrb_integer(fileno) : -1;
}

/* The stream an IO writes, or IOError when it is not one for writing. */
static tb_script_stream tb_script_console_output(mrb_state *mrb, mrb_value io)
{
    mrb_int fileno = tb_script_console_fileno(mrb, io);
    if (fileno == TB_SCRIPT_STDOUT)
    {
        return TB_SCRIPT_OUTPUT;
    }
    if (fileno == TB_SCRIPT_STDERR)
    {
        return TB_SCRIPT_ERROR;
    }
    mrb_raise(mrb, tb_script_console_io_error(mrb), "not opened for writing");
}

static void tb_script_console_input(mrb_state *mrb, mrb_value io)
{
    if (tb_script_console_fileno(mrb, io) != TB_SCRIPT_STDIN)
    {
        mrb_raise(mrb, tb_script_console_io_error(mrb), "not opened for reading");
    }
}

static void tb_script_console_write(mrb_state *mrb, tb_script_stream stream, mrb_value text)
{
    tb_script *script = (tb_script *)mrb->ud;
    const tb_script_console *console = script->console;
    if (!console->write_stream(console->context, stream, RSTRING_PTR(text),
                               (size_t)RSTRING_LEN(text)))
    {
        mrb_raise(mrb, tb_script_console_io_error(mrb),
                  stream == TB_SCRIPT_ERROR ? "could not write to standard error"
                                            : "could not write to standard output");
    }
}

/* Reads more input into the state's buffer; false at its end. */
static bool tb_script_console_fill(mrb_state *mrb, tb_script *script)
{
    if (script->input_ended)
    {
        return false;
    }
    if (script->input_capacity - script->input_length < TB_SCRIPT_CONSOLE_CHUNK)
    {
        size_t capacity =
            script->input_capacity == 0 ? TB_SCRIPT_CONSOLE_CHUNK * 2 : script->input_capacity * 2;
        script->input = (char *)tb_realloc(script->input, capacity);
        script->input_capacity = capacity;
    }
    const tb_script_console *console = script->console;
    size_t got = 0;
    if (!console->read_input(console->context, script->input + script->input_length,
                             TB_SCRIPT_CONSOLE_CHUNK, &got))
    {
        mrb_raise(mrb, tb_script_console_io_error(mrb), "could not read standard input");
    }
    if (got == 0)
    {
        script->input_ended = true;
        return false;
    }
    script->input_length += got;
    return true;
}

/* The next `length` bytes of the buffer, as a String, taken from it. */
static mrb_value tb_script_console_take(mrb_state *mrb, tb_script *script, size_t length)
{
    mrb_value text = mrb_str_new(mrb, script->input, (mrb_int)length);
    memmove(script->input, script->input + length, script->input_length - length);
    script->input_length -= length;
    return text;
}

/* The next line of input with its "\n", the rest at the end, or nil after it. */
static mrb_value tb_script_console_line(mrb_state *mrb)
{
    tb_script *script = (tb_script *)mrb->ud;
    size_t scanned = 0;
    for (;;)
    {
        for (size_t index = scanned; index < script->input_length; index++)
        {
            if (script->input[index] == '\n')
            {
                return tb_script_console_take(mrb, script, index + 1);
            }
        }
        scanned = script->input_length;
        if (!tb_script_console_fill(mrb, script))
        {
            break;
        }
    }
    if (script->input_length == 0)
    {
        return mrb_nil_value();
    }
    return tb_script_console_take(mrb, script, script->input_length);
}

/* ---------------------------------------------------------------------------
 * What puts, print and p write.
 * ------------------------------------------------------------------------- */

/* puts's text of one object: an array's elements, each on its line. */
static void tb_script_console_put(mrb_state *mrb, mrb_value text, mrb_value value, int depth)
{
    if (mrb_array_p(value) && depth >= TB_SCRIPT_CONSOLE_DEPTH)
    {
        mrb_str_cat_lit(mrb, text, "[...]\n");
        return;
    }
    if (mrb_array_p(value))
    {
        for (mrb_int index = 0; index < RARRAY_LEN(value); index++)
        {
            tb_script_console_put(mrb, text, RARRAY_PTR(value)[index], depth + 1);
        }
        return;
    }
    mrb_value line = mrb_nil_p(value) ? mrb_str_new(mrb, NULL, 0) : mrb_obj_as_string(mrb, value);
    mrb_str_cat_str(mrb, text, line);
    mrb_int length = RSTRING_LEN(line);
    if (length == 0 || RSTRING_PTR(line)[length - 1] != '\n')
    {
        mrb_str_cat_lit(mrb, text, "\n");
    }
}

static mrb_value tb_script_console_puts_text(mrb_state *mrb, const mrb_value *values, mrb_int count)
{
    mrb_value text = mrb_str_new(mrb, NULL, 0);
    if (count == 0)
    {
        mrb_str_cat_lit(mrb, text, "\n");
    }
    for (mrb_int index = 0; index < count; index++)
    {
        tb_script_console_put(mrb, text, values[index], 0);
    }
    return text;
}

static mrb_value tb_script_console_print_text(mrb_state *mrb, const mrb_value *values,
                                              mrb_int count)
{
    mrb_value text = mrb_str_new(mrb, NULL, 0);
    for (mrb_int index = 0; index < count; index++)
    {
        mrb_str_cat_str(mrb, text, mrb_obj_as_string(mrb, values[index]));
    }
    return text;
}

/* ---------------------------------------------------------------------------
 * IO.
 * ------------------------------------------------------------------------- */

/* IO#puts(*objects): each on its line; arrays' elements each on theirs. */
static mrb_value tb_script_io_puts(mrb_state *mrb, mrb_value self)
{
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    tb_script_stream stream = tb_script_console_output(mrb, self);
    tb_script_console_write(mrb, stream, tb_script_console_puts_text(mrb, values, count));
    return mrb_nil_value();
}

/* IO#print(*objects): their strings, one after another. */
static mrb_value tb_script_io_print(mrb_state *mrb, mrb_value self)
{
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    tb_script_stream stream = tb_script_console_output(mrb, self);
    tb_script_console_write(mrb, stream, tb_script_console_print_text(mrb, values, count));
    return mrb_nil_value();
}

/* IO#write(*objects): as print, and returns the bytes written. */
static mrb_value tb_script_io_write(mrb_state *mrb, mrb_value self)
{
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    tb_script_stream stream = tb_script_console_output(mrb, self);
    mrb_value text = tb_script_console_print_text(mrb, values, count);
    tb_script_console_write(mrb, stream, text);
    return mrb_int_value(mrb, RSTRING_LEN(text));
}

/* IO#<<(object): writes its string; returns the IO, to chain. */
static mrb_value tb_script_io_append(mrb_state *mrb, mrb_value self)
{
    mrb_value value = mrb_nil_value();
    mrb_get_args(mrb, "o", &value);
    tb_script_stream stream = tb_script_console_output(mrb, self);
    tb_script_console_write(mrb, stream, mrb_obj_as_string(mrb, value));
    return self;
}

/* IO#gets: the next line, with its "\n"; nil at the end of the input. */
static mrb_value tb_script_io_gets(mrb_state *mrb, mrb_value self)
{
    tb_script_console_input(mrb, self);
    return tb_script_console_line(mrb);
}

/* IO#read: the rest of the input; "" at its end. */
static mrb_value tb_script_io_read(mrb_state *mrb, mrb_value self)
{
    tb_script_console_input(mrb, self);
    tb_script *script = (tb_script *)mrb->ud;
    while (tb_script_console_fill(mrb, script))
    {
    }
    return tb_script_console_take(mrb, script, script->input_length);
}

/* IO#each_line { |line| }: each line of the input, to its end. */
static mrb_value tb_script_io_each_line(mrb_state *mrb, mrb_value self)
{
    mrb_value block = mrb_nil_value();
    mrb_get_args(mrb, "&!", &block);
    tb_script_console_input(mrb, self);
    for (;;)
    {
        mrb_value line = tb_script_console_line(mrb);
        if (mrb_nil_p(line))
        {
            return self;
        }
        mrb_yield(mrb, block, line);
    }
}

/* IO#flush: writes out what the streams hold; returns the IO. */
static mrb_value tb_script_io_flush(mrb_state *mrb, mrb_value self)
{
    tb_script *script = (tb_script *)mrb->ud;
    const tb_script_console *console = script->console;
    if (!console->flush(console->context))
    {
        mrb_raise(mrb, tb_script_console_io_error(mrb), "could not flush the standard streams");
    }
    return self;
}

/* IO#fileno: 0, 1 or 2. */
static mrb_value tb_script_io_fileno(mrb_state *mrb, mrb_value self)
{
    return mrb_int_value(mrb, tb_script_console_fileno(mrb, self));
}

/* IO#inspect: "#<IO:<STDOUT>>". */
static mrb_value tb_script_io_inspect(mrb_state *mrb, mrb_value self)
{
    static const char *const names[] = {"#<IO:<STDIN>>", "#<IO:<STDOUT>>", "#<IO:<STDERR>>"};
    mrb_int fileno = tb_script_console_fileno(mrb, self);
    if (fileno < 0 || fileno > TB_SCRIPT_STDERR)
    {
        return mrb_str_new_lit(mrb, "#<IO>");
    }
    return mrb_str_new_cstr(mrb, names[fileno]);
}

/* ---------------------------------------------------------------------------
 * Kernel, and SystemExit.
 * ------------------------------------------------------------------------- */

static mrb_value tb_script_console_global(mrb_state *mrb, const char *name)
{
    return mrb_gv_get(mrb, mrb_intern_cstr(mrb, name));
}

/* Kernel#puts(*objects): $stdout.puts. */
static mrb_value tb_script_k_puts(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    return mrb_funcall_argv(mrb, tb_script_console_global(mrb, "$stdout"),
                            mrb_intern_lit(mrb, "puts"), count, values);
}

/* Kernel#print(*objects): $stdout.print. */
static mrb_value tb_script_k_print(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    return mrb_funcall_argv(mrb, tb_script_console_global(mrb, "$stdout"),
                            mrb_intern_lit(mrb, "print"), count, values);
}

/* Kernel#p(*objects): their inspections on $stdout, a line each; returns
 * nil, the object, or an array of the objects, as Ruby's does. */
static mrb_value tb_script_k_p(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    mrb_value text = mrb_str_new(mrb, NULL, 0);
    for (mrb_int index = 0; index < count; index++)
    {
        mrb_str_cat_str(mrb, text, mrb_inspect(mrb, values[index]));
        mrb_str_cat_lit(mrb, text, "\n");
    }
    (void)mrb_funcall_argv(mrb, tb_script_console_global(mrb, "$stdout"),
                           mrb_intern_lit(mrb, "write"), 1, &text);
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

/* Kernel#gets: $stdin.gets. ARGV is the program's, never files to read. */
static mrb_value tb_script_k_gets(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return mrb_funcall_argv(mrb, tb_script_console_global(mrb, "$stdin"),
                            mrb_intern_lit(mrb, "gets"), 0, NULL);
}

/* Kernel#warn(*messages): $stderr.puts, when there are any. */
static mrb_value tb_script_k_warn(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*", &values, &count);
    if (count > 0)
    {
        (void)mrb_funcall_argv(mrb, tb_script_console_global(mrb, "$stderr"),
                               mrb_intern_lit(mrb, "puts"), count, values);
    }
    return mrb_nil_value();
}

/* Raises SystemExit with a status and a message. */
static mrb_noreturn void tb_script_console_exit(mrb_state *mrb, mrb_int status, mrb_value message)
{
    mrb_value exception = mrb_exc_new_str(mrb, mrb_class_get(mrb, "SystemExit"), message);
    mrb_iv_set(mrb, exception, mrb_intern_lit(mrb, "@status"), mrb_int_value(mrb, status));
    mrb_exc_raise(mrb, exception);
}

/* Kernel#exit(status = true): ends the program, raising SystemExit. true is
 * 0, false is 1, and an Integer is itself. */
static mrb_value tb_script_k_exit(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value given = mrb_true_value();
    mrb_get_args(mrb, "|o", &given);
    mrb_int status = 0;
    if (mrb_integer_p(given))
    {
        status = mrb_integer(given);
    }
    else if (mrb_false_p(given))
    {
        status = 1;
    }
    else if (!mrb_true_p(given))
    {
        mrb_raise(mrb, E_TYPE_ERROR, "exit takes true, false or an Integer");
    }
    tb_script_console_exit(mrb, status, mrb_str_new_lit(mrb, "exit"));
}

/* Kernel#abort(message = nil): writes the message to $stderr, and exits 1. */
static mrb_value tb_script_k_abort(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value message = mrb_nil_value();
    mrb_get_args(mrb, "|S!", &message);
    if (mrb_nil_p(message))
    {
        tb_script_console_exit(mrb, 1, mrb_str_new_lit(mrb, "exit"));
    }
    (void)mrb_funcall_argv(mrb, tb_script_console_global(mrb, "$stderr"),
                           mrb_intern_lit(mrb, "puts"), 1, &message);
    tb_script_console_exit(mrb, 1, message);
}

/* SystemExit#status: the status it ends the program with. */
static mrb_value tb_script_exit_status(mrb_state *mrb, mrb_value self)
{
    mrb_value status = mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@status"));
    return mrb_integer_p(status) ? status : mrb_int_value(mrb, 0);
}

/* SystemExit#success?: whether the status is 0. */
static mrb_value tb_script_exit_success(mrb_state *mrb, mrb_value self)
{
    mrb_value status = tb_script_exit_status(mrb, self);
    return mrb_bool_value(mrb_integer(status) == 0);
}

/* ---------------------------------------------------------------------------
 * The definition.
 * ------------------------------------------------------------------------- */

static mrb_value tb_script_console_stream(mrb_state *mrb, struct RClass *io, mrb_int fileno,
                                          const char *constant, const char *global)
{
    mrb_value stream = mrb_obj_value(mrb_obj_alloc(mrb, MRB_TT_OBJECT, io));
    mrb_iv_set(mrb, stream, mrb_intern_lit(mrb, "@fileno"), mrb_int_value(mrb, fileno));
    mrb_define_global_const(mrb, constant, stream);
    mrb_gv_set(mrb, mrb_intern_cstr(mrb, global), stream);
    return stream;
}

mrb_value tb_script_console_define(mrb_state *mrb, void *userdata)
{
    tb_script *script = (tb_script *)userdata;
    mrb_define_class(mrb, "IOError", E_STANDARD_ERROR);
    struct RClass *system_exit = mrb_define_class(mrb, "SystemExit", mrb->eException_class);
    mrb_define_method(mrb, system_exit, "status", tb_script_exit_status, MRB_ARGS_NONE());
    mrb_define_method(mrb, system_exit, "success?", tb_script_exit_success, MRB_ARGS_NONE());

    struct RClass *io = mrb_define_class(mrb, "IO", mrb->object_class);
    /* The three streams are the only IO: no script opens another. */
    mrb_undef_class_method(mrb, io, "new");
    mrb_define_method(mrb, io, "puts", tb_script_io_puts, MRB_ARGS_ANY());
    mrb_define_method(mrb, io, "print", tb_script_io_print, MRB_ARGS_ANY());
    mrb_define_method(mrb, io, "write", tb_script_io_write, MRB_ARGS_ANY());
    mrb_define_method(mrb, io, "<<", tb_script_io_append, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, io, "gets", tb_script_io_gets, MRB_ARGS_NONE());
    mrb_define_method(mrb, io, "read", tb_script_io_read, MRB_ARGS_NONE());
    mrb_define_method(mrb, io, "each_line", tb_script_io_each_line, MRB_ARGS_BLOCK());
    mrb_define_method(mrb, io, "flush", tb_script_io_flush, MRB_ARGS_NONE());
    mrb_define_method(mrb, io, "fileno", tb_script_io_fileno, MRB_ARGS_NONE());
    mrb_define_method(mrb, io, "inspect", tb_script_io_inspect, MRB_ARGS_NONE());
    (void)tb_script_console_stream(mrb, io, TB_SCRIPT_STDIN, "STDIN", "$stdin");
    (void)tb_script_console_stream(mrb, io, TB_SCRIPT_STDOUT, "STDOUT", "$stdout");
    (void)tb_script_console_stream(mrb, io, TB_SCRIPT_STDERR, "STDERR", "$stderr");

    mrb_value arguments = mrb_ary_new_capa(mrb, (mrb_int)script->argument_count);
    for (size_t index = 0; index < script->argument_count; index++)
    {
        mrb_ary_push(mrb, arguments, mrb_str_new_cstr(mrb, script->arguments[index]));
    }
    mrb_define_global_const(mrb, "ARGV", arguments);

    struct RClass *kernel = mrb->kernel_module;
    mrb_define_method(mrb, kernel, "puts", tb_script_k_puts, MRB_ARGS_ANY());
    mrb_define_method(mrb, kernel, "print", tb_script_k_print, MRB_ARGS_ANY());
    mrb_define_method(mrb, kernel, "p", tb_script_k_p, MRB_ARGS_ANY());
    mrb_define_method(mrb, kernel, "gets", tb_script_k_gets, MRB_ARGS_NONE());
    mrb_define_method(mrb, kernel, "warn", tb_script_k_warn, MRB_ARGS_ANY());
    mrb_define_method(mrb, kernel, "exit", tb_script_k_exit, MRB_ARGS_OPT(1));
    mrb_define_method(mrb, kernel, "abort", tb_script_k_abort, MRB_ARGS_OPT(1));
    return mrb_nil_value();
}
